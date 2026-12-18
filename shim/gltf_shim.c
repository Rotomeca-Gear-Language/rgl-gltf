#include "gltf_shim.h"

#define CGLTF_IMPLEMENTATION
#include "../vendor/cgltf/cgltf.h"
#include "../vendor/meshoptimizer/src/meshoptimizer.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DOC_SLOTS 64
#define BUF_SLOTS 8192

typedef struct
{
    cgltf_data* data;
    void** decoded;      /* tampons décompressés (EXT_meshopt_compression), à libérer avec le document */
    size_t decoded_count;
} Doc;

typedef struct
{
    int kind;
    int stride;
    int count;
    void* data;
} Buf;

static Doc* docs[DOC_SLOTS];
static Buf* bufs[BUF_SLOTS];
static char error_text[256] = "";
static double last_simplify_error = 0.0;

static void set_error(const char* what, const char* detail)
{
    snprintf(error_text, sizeof error_text, "%s%s%s", what, detail ? " : " : "", detail ? detail : "");
}

const char* gltf_error(void)
{
    return error_text;
}

/* ---------- tampons ---------- */

static size_t kind_size(int kind)
{
    return kind == GLTF_BUF_BYTE ? 1 : 4;
}

uint32_t gltf_buf_new(int kind, int stride, int count)
{
    if (kind < GLTF_BUF_FLOAT || kind > GLTF_BUF_BYTE || stride < 1 || count < 0) return 0;
    for (uint32_t i = 0; i < BUF_SLOTS; ++i)
    {
        if (bufs[i]) continue;
        Buf* buf = (Buf*)calloc(1, sizeof(Buf));
        if (!buf) return 0;
        size_t bytes = kind_size(kind) * (size_t)stride * (size_t)count;
        buf->data = calloc(bytes ? bytes : 1, 1);
        if (!buf->data) { free(buf); return 0; }
        buf->kind = kind;
        buf->stride = stride;
        buf->count = count;
        bufs[i] = buf;
        return i + 1;
    }
    set_error("trop de tampons ouverts", NULL);
    return 0;
}

static Buf* buf_get(uint32_t handle)
{
    return handle >= 1 && handle <= BUF_SLOTS ? bufs[handle - 1] : NULL;
}

void gltf_buf_free(uint32_t handle)
{
    Buf* buf = buf_get(handle);
    if (!buf) return;
    free(buf->data);
    free(buf);
    bufs[handle - 1] = NULL;
}

int gltf_buf_count(uint32_t handle)
{
    Buf* buf = buf_get(handle);
    return buf ? buf->count : 0;
}

int gltf_buf_stride(uint32_t handle)
{
    Buf* buf = buf_get(handle);
    return buf ? buf->stride : 0;
}

static int buf_in_range(const Buf* buf, int index)
{
    return buf && index >= 0 && (long long)index < (long long)buf->count * buf->stride;
}

double gltf_buf_float(uint32_t handle, int index)
{
    Buf* buf = buf_get(handle);
    return buf_in_range(buf, index) && buf->kind == GLTF_BUF_FLOAT ? ((float*)buf->data)[index] : 0.0;
}

uint32_t gltf_buf_uint(uint32_t handle, int index)
{
    Buf* buf = buf_get(handle);
    if (!buf_in_range(buf, index)) return 0;
    if (buf->kind == GLTF_BUF_UINT) return ((uint32_t*)buf->data)[index];
    if (buf->kind == GLTF_BUF_BYTE) return ((uint8_t*)buf->data)[index];
    return 0;
}

void gltf_buf_set_float(uint32_t handle, int index, double value)
{
    Buf* buf = buf_get(handle);
    if (buf_in_range(buf, index) && buf->kind == GLTF_BUF_FLOAT) ((float*)buf->data)[index] = (float)value;
}

void gltf_buf_set_uint(uint32_t handle, int index, uint32_t value)
{
    Buf* buf = buf_get(handle);
    if (!buf_in_range(buf, index)) return;
    if (buf->kind == GLTF_BUF_UINT) ((uint32_t*)buf->data)[index] = value;
    else if (buf->kind == GLTF_BUF_BYTE) ((uint8_t*)buf->data)[index] = (uint8_t)value;
}

/* ---------- documents ---------- */

static Doc* doc_get(uint32_t handle)
{
    return handle >= 1 && handle <= DOC_SLOTS ? docs[handle - 1] : NULL;
}

static cgltf_data* data_of(uint32_t handle)
{
    Doc* doc = doc_get(handle);
    return doc ? doc->data : NULL;
}

/* Décompresse les vues de tampon EXT_meshopt_compression ; cgltf lit ensuite `view->data`. */
static int decode_meshopt(Doc* doc)
{
    cgltf_data* data = doc->data;
    size_t compressed = 0;
    for (cgltf_size i = 0; i < data->buffer_views_count; ++i)
        if (data->buffer_views[i].has_meshopt_compression) ++compressed;
    if (!compressed) return 1;

    doc->decoded = (void**)calloc(compressed, sizeof(void*));
    if (!doc->decoded) return 0;

    for (cgltf_size i = 0; i < data->buffer_views_count; ++i)
    {
        cgltf_buffer_view* view = &data->buffer_views[i];
        if (!view->has_meshopt_compression) continue;
        const cgltf_meshopt_compression* mc = &view->meshopt_compression;
        if (!mc->buffer || !mc->buffer->data || mc->offset + mc->size > mc->buffer->size)
        {
            set_error("EXT_meshopt_compression", "tampon source absent ou trop court");
            return 0;
        }
        size_t bytes = mc->count * mc->stride;
        unsigned char* out = (unsigned char*)malloc(bytes ? bytes : 1);
        if (!out) return 0;
        doc->decoded[doc->decoded_count++] = out;

        const unsigned char* source = (const unsigned char*)mc->buffer->data + mc->offset;
        int result = -1;
        switch (mc->mode)
        {
        case cgltf_meshopt_compression_mode_attributes:
            result = meshopt_decodeVertexBuffer(out, mc->count, mc->stride, source, mc->size);
            break;
        case cgltf_meshopt_compression_mode_triangles:
            result = meshopt_decodeIndexBuffer(out, mc->count, mc->stride, source, mc->size);
            break;
        case cgltf_meshopt_compression_mode_indices:
            result = meshopt_decodeIndexSequence(out, mc->count, mc->stride, source, mc->size);
            break;
        default:
            break;
        }
        if (result != 0)
        {
            set_error("EXT_meshopt_compression", "décompression refusée");
            return 0;
        }
        switch (mc->filter)
        {
        case cgltf_meshopt_compression_filter_octahedral: meshopt_decodeFilterOct(out, mc->count, mc->stride); break;
        case cgltf_meshopt_compression_filter_quaternion: meshopt_decodeFilterQuat(out, mc->count, mc->stride); break;
        case cgltf_meshopt_compression_filter_exponential: meshopt_decodeFilterExp(out, mc->count, mc->stride); break;
        default: break;
        }
        view->data = out;
    }
    return 1;
}

uint32_t gltf_load(const char* path)
{
    uint32_t slot = 0;
    for (uint32_t i = 0; i < DOC_SLOTS; ++i)
        if (!docs[i]) { slot = i + 1; break; }
    if (!slot) { set_error("trop de documents ouverts", NULL); return 0; }

    cgltf_options options;
    memset(&options, 0, sizeof options);
    cgltf_data* data = NULL;
    cgltf_result result = cgltf_parse_file(&options, path, &data);
    if (result != cgltf_result_success) { set_error("lecture du fichier glTF refusée", path); return 0; }
    result = cgltf_load_buffers(&options, data, path);
    if (result != cgltf_result_success) { set_error("chargement des tampons refusé", path); cgltf_free(data); return 0; }
    result = cgltf_validate(data);
    if (result != cgltf_result_success) { set_error("fichier glTF invalide", path); cgltf_free(data); return 0; }

    Doc* doc = (Doc*)calloc(1, sizeof(Doc));
    if (!doc) { cgltf_free(data); return 0; }
    doc->data = data;
    if (!decode_meshopt(doc))
    {
        for (size_t i = 0; i < doc->decoded_count; ++i) free(doc->decoded[i]);
        free(doc->decoded);
        free(doc);
        cgltf_free(data);
        return 0;
    }
    docs[slot - 1] = doc;
    return slot;
}

void gltf_free(uint32_t handle)
{
    Doc* doc = doc_get(handle);
    if (!doc) return;
    cgltf_free(doc->data);
    for (size_t i = 0; i < doc->decoded_count; ++i) free(doc->decoded[i]);
    free(doc->decoded);
    free(doc);
    docs[handle - 1] = NULL;
}

#define IN(index, count) ((index) >= 0 && (cgltf_size)(index) < (count))

int gltf_count(uint32_t handle, int kind)
{
    cgltf_data* d = data_of(handle);
    if (!d) return 0;
    switch (kind)
    {
    case GLTF_MESH: return (int)d->meshes_count;
    case GLTF_MATERIAL: return (int)d->materials_count;
    case GLTF_TEXTURE: return (int)d->textures_count;
    case GLTF_IMAGE: return (int)d->images_count;
    case GLTF_NODE: return (int)d->nodes_count;
    case GLTF_SKIN: return (int)d->skins_count;
    case GLTF_ANIMATION: return (int)d->animations_count;
    default: return 0;
    }
}

const char* gltf_name(uint32_t handle, int kind, int index)
{
    cgltf_data* d = data_of(handle);
    const char* name = NULL;
    if (d && index >= 0 && (cgltf_size)index < (cgltf_size)gltf_count(handle, kind))
    {
        switch (kind)
        {
        case GLTF_MESH: name = d->meshes[index].name; break;
        case GLTF_MATERIAL: name = d->materials[index].name; break;
        case GLTF_TEXTURE: name = d->textures[index].name; break;
        case GLTF_IMAGE: name = d->images[index].name; break;
        case GLTF_NODE: name = d->nodes[index].name; break;
        case GLTF_SKIN: name = d->skins[index].name; break;
        case GLTF_ANIMATION: name = d->animations[index].name; break;
        default: break;
        }
    }
    return name ? name : "";
}

static cgltf_scene* default_scene(cgltf_data* d)
{
    if (d->scene) return d->scene;
    return d->scenes_count ? &d->scenes[0] : NULL;
}

int gltf_root_count(uint32_t handle)
{
    cgltf_data* d = data_of(handle);
    cgltf_scene* scene = d ? default_scene(d) : NULL;
    return scene ? (int)scene->nodes_count : 0;
}

int gltf_root(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    cgltf_scene* scene = d ? default_scene(d) : NULL;
    if (!scene || !IN(index, scene->nodes_count)) return -1;
    return (int)(scene->nodes[index] - d->nodes);
}

/* ---------- maillages ---------- */

static cgltf_primitive* primitive_of(uint32_t handle, int mesh, int prim)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(mesh, d->meshes_count)) return NULL;
    cgltf_mesh* m = &d->meshes[mesh];
    return IN(prim, m->primitives_count) ? &m->primitives[prim] : NULL;
}

int gltf_primitive_count(uint32_t handle, int mesh)
{
    cgltf_data* d = data_of(handle);
    return d && IN(mesh, d->meshes_count) ? (int)d->meshes[mesh].primitives_count : 0;
}

int gltf_prim_mode(uint32_t handle, int mesh, int prim)
{
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    /* L'enum cgltf commence par « invalid » : on rend le mode glTF brut (0 points … 4 triangles … 6 éventail). */
    return p && p->type != cgltf_primitive_type_invalid ? (int)p->type - 1 : -1;
}

int gltf_prim_material(uint32_t handle, int mesh, int prim)
{
    cgltf_data* d = data_of(handle);
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    return d && p && p->material ? (int)(p->material - d->materials) : -1;
}

/* Dépaquette un attribut (de sommet ou de cible de morphing) en tampon ; joints en entiers, le reste en flottants. */
static uint32_t unpack_attribute(const cgltf_attribute* a)
{
    cgltf_size components = cgltf_num_components(a->data->type);
    cgltf_size count = a->data->count;
    int is_joints = a->type == cgltf_attribute_type_joints;
    uint32_t handle_out = gltf_buf_new(is_joints ? GLTF_BUF_UINT : GLTF_BUF_FLOAT, (int)components, (int)count);
    if (!handle_out) return 0;
    Buf* out = buf_get(handle_out);
    cgltf_size total = count * components;
    float* floats = is_joints ? (float*)malloc(total * sizeof(float) + 1) : (float*)out->data;
    if (!floats) { gltf_buf_free(handle_out); return 0; }
    cgltf_size got = cgltf_accessor_unpack_floats(a->data, floats, total);
    if (got != total)
    {
        set_error("accesseur illisible", a->name);
        if (is_joints) free(floats);
        gltf_buf_free(handle_out);
        return 0;
    }
    if (is_joints)
    {
        for (cgltf_size k = 0; k < total; ++k) ((uint32_t*)out->data)[k] = (uint32_t)floats[k];
        free(floats);
    }
    return handle_out;
}

uint32_t gltf_prim_attribute(uint32_t handle, int mesh, int prim, int attribute, int set)
{
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    if (!p) return 0;
    for (cgltf_size i = 0; i < p->attributes_count; ++i)
    {
        const cgltf_attribute* a = &p->attributes[i];
        if ((int)a->type != attribute || a->index != set || !a->data) continue;
        return unpack_attribute(a);
    }
    return 0;
}

/* ---------- morphing ---------- */

int gltf_prim_target_count(uint32_t handle, int mesh, int prim)
{
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    return p ? (int)p->targets_count : 0;
}

/* Déplacements d'une cible : position (3), normale (3) ou tangente (3) selon `attribute` ; 0 si absent. */
uint32_t gltf_prim_target_attribute(uint32_t handle, int mesh, int prim, int target, int attribute)
{
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    if (!p || !IN(target, p->targets_count)) return 0;
    const cgltf_morph_target* t = &p->targets[target];
    for (cgltf_size i = 0; i < t->attributes_count; ++i)
    {
        const cgltf_attribute* a = &t->attributes[i];
        if ((int)a->type != attribute || !a->data) continue;
        return unpack_attribute(a);
    }
    return 0;
}

static uint32_t weights_buffer(const cgltf_float* weights, cgltf_size count)
{
    if (!weights || !count) return 0;
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_FLOAT, 1, (int)count);
    if (!out_handle) return 0;
    memcpy(buf_get(out_handle)->data, weights, count * sizeof(float));
    return out_handle;
}

/* Poids par défaut d'un maillage ; 0 s'il n'en a pas (tous nuls). */
uint32_t gltf_mesh_weights(uint32_t handle, int mesh)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(mesh, d->meshes_count)) return 0;
    return weights_buffer(d->meshes[mesh].weights, d->meshes[mesh].weights_count);
}

/* Nom d'une cible de morphing d'un maillage, ou "". */
const char* gltf_mesh_target_name(uint32_t handle, int mesh, int target)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(mesh, d->meshes_count)) return "";
    const cgltf_mesh* m = &d->meshes[mesh];
    return IN(target, m->target_names_count) && m->target_names[target] ? m->target_names[target] : "";
}

static uint32_t prim_indices_raw(uint32_t handle, int mesh, int prim)
{
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    if (!p) return 0;
    if (p->indices)
    {
        cgltf_size count = p->indices->count;
        uint32_t out_handle = gltf_buf_new(GLTF_BUF_UINT, 1, (int)count);
        if (!out_handle) return 0;
        Buf* out = buf_get(out_handle);
        if (cgltf_accessor_unpack_indices(p->indices, out->data, sizeof(uint32_t), count) != count)
        {
            set_error("indices illisibles", NULL);
            gltf_buf_free(out_handle);
            return 0;
        }
        return out_handle;
    }
    for (cgltf_size i = 0; i < p->attributes_count; ++i)
    {
        if (p->attributes[i].type != cgltf_attribute_type_position || !p->attributes[i].data) continue;
        cgltf_size count = p->attributes[i].data->count;
        uint32_t out_handle = gltf_buf_new(GLTF_BUF_UINT, 1, (int)count);
        if (!out_handle) return 0;
        uint32_t* values = (uint32_t*)buf_get(out_handle)->data;
        for (cgltf_size k = 0; k < count; ++k) values[k] = (uint32_t)k;
        return out_handle;
    }
    return 0;
}

/* Convertit des indices bruts selon le mode : bande et éventail deviennent des triangles, bande et boucle de
   lignes deviennent des lignes. Points, lignes et triangles sont rendus tels quels. */
static uint32_t convert_indices(uint32_t raw_handle, cgltf_primitive_type type)
{
    Buf* raw = buf_get(raw_handle);
    if (!raw) return 0;
    cgltf_size n = (cgltf_size)raw->count;
    const uint32_t* in = (const uint32_t*)raw->data;
    cgltf_size out_count = 0;
    switch (type)
    {
        case cgltf_primitive_type_triangle_strip:
        case cgltf_primitive_type_triangle_fan: out_count = n >= 3 ? (n - 2) * 3 : 0; break;
        case cgltf_primitive_type_line_strip: out_count = n >= 2 ? (n - 1) * 2 : 0; break;
        case cgltf_primitive_type_line_loop: out_count = n >= 2 ? n * 2 : 0; break;
        default: return raw_handle;
    }
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_UINT, 1, (int)out_count);
    if (!out_handle) { gltf_buf_free(raw_handle); return 0; }
    uint32_t* out = (uint32_t*)buf_get(out_handle)->data;
    switch (type)
    {
        case cgltf_primitive_type_triangle_strip:
            for (cgltf_size i = 0; i + 2 < n; ++i)
            {
                /* L'alternance de sens garde l'orientation des faces. */
                out[i * 3] = in[i + (i & 1)];
                out[i * 3 + 1] = in[i + 1 - (i & 1)];
                out[i * 3 + 2] = in[i + 2];
            }
            break;
        case cgltf_primitive_type_triangle_fan:
            for (cgltf_size i = 0; i + 2 < n; ++i)
            {
                out[i * 3] = in[0];
                out[i * 3 + 1] = in[i + 1];
                out[i * 3 + 2] = in[i + 2];
            }
            break;
        default:
            for (cgltf_size i = 0; i + 1 < n; ++i) { out[i * 2] = in[i]; out[i * 2 + 1] = in[i + 1]; }
            if (type == cgltf_primitive_type_line_loop) { out[(n - 1) * 2] = in[n - 1]; out[(n - 1) * 2 + 1] = in[0]; }
            break;
    }
    gltf_buf_free(raw_handle);
    return out_handle;
}

uint32_t gltf_prim_indices(uint32_t handle, int mesh, int prim)
{
    cgltf_primitive* p = primitive_of(handle, mesh, prim);
    uint32_t raw = prim_indices_raw(handle, mesh, prim);
    return p && raw ? convert_indices(raw, p->type) : raw;
}

/* ---------- matériaux ---------- */

static cgltf_material* material_of(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    return d && IN(index, d->materials_count) ? &d->materials[index] : NULL;
}

double gltf_mat_base_color(uint32_t handle, int material, int c)
{
    cgltf_material* m = material_of(handle, material);
    if (!m || c < 0 || c > 3) return 0.0;
    return m->has_pbr_metallic_roughness ? m->pbr_metallic_roughness.base_color_factor[c] : 1.0;
}

double gltf_mat_metallic(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m && m->has_pbr_metallic_roughness ? m->pbr_metallic_roughness.metallic_factor : 1.0;
}

double gltf_mat_roughness(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m && m->has_pbr_metallic_roughness ? m->pbr_metallic_roughness.roughness_factor : 1.0;
}

double gltf_mat_emissive(uint32_t handle, int material, int c)
{
    cgltf_material* m = material_of(handle, material);
    return m && c >= 0 && c < 3 ? m->emissive_factor[c] : 0.0;
}

int gltf_mat_alpha_mode(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m ? (int)m->alpha_mode : 0;
}

double gltf_mat_alpha_cutoff(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m ? m->alpha_cutoff : 0.5;
}

int gltf_mat_double_sided(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m && m->double_sided ? 1 : 0;
}

int gltf_mat_unlit(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m && m->unlit ? 1 : 0;
}

static const cgltf_texture_view* view_of(cgltf_material* m, int slot)
{
    switch (slot)
    {
    case 0: return m->has_pbr_metallic_roughness ? &m->pbr_metallic_roughness.base_color_texture : NULL;
    case 1: return m->has_pbr_metallic_roughness ? &m->pbr_metallic_roughness.metallic_roughness_texture : NULL;
    case 2: return &m->normal_texture;
    case 3: return &m->occlusion_texture;
    case 4: return &m->emissive_texture;
    default: return NULL;
    }
}

int gltf_mat_texture(uint32_t handle, int material, int slot)
{
    cgltf_data* d = data_of(handle);
    cgltf_material* m = material_of(handle, material);
    const cgltf_texture_view* v = m ? view_of(m, slot) : NULL;
    return d && v && v->texture ? (int)(v->texture - d->textures) : -1;
}

/* Jeu de coordonnées effectif : KHR_texture_transform peut le forcer. */
static int view_texcoord(const cgltf_texture_view* v)
{
    if (!v || !v->texture) return 0;
    return v->has_transform && v->transform.has_texcoord ? (int)v->transform.texcoord : (int)v->texcoord;
}

int gltf_mat_texcoord(uint32_t handle, int material, int slot)
{
    cgltf_material* m = material_of(handle, material);
    return view_texcoord(m ? view_of(m, slot) : NULL);
}

int gltf_texture_image(uint32_t handle, int texture)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(texture, d->textures_count) || !d->textures[texture].image) return -1;
    return (int)(d->textures[texture].image - d->images);
}

const char* gltf_image_uri(uint32_t handle, int image)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(image, d->images_count)) return "";
    const char* uri = d->images[image].uri;
    return uri && strncmp(uri, "data:", 5) != 0 ? uri : "";
}

const char* gltf_image_mime(uint32_t handle, int image)
{
    cgltf_data* d = data_of(handle);
    return d && IN(image, d->images_count) && d->images[image].mime_type ? d->images[image].mime_type : "";
}

uint32_t gltf_image_bytes(uint32_t handle, int image)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(image, d->images_count)) return 0;
    const cgltf_buffer_view* view = d->images[image].buffer_view;
    if (!view || !view->buffer || !view->buffer->data) return 0;
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_BYTE, 1, (int)view->size);
    if (!out_handle) return 0;
    const unsigned char* source = view->data ? (const unsigned char*)view->data : (const unsigned char*)view->buffer->data + view->offset;
    memcpy(buf_get(out_handle)->data, source, view->size);
    return out_handle;
}

/* ---------- nœuds et squelettes ---------- */

static cgltf_node* node_of(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    return d && IN(index, d->nodes_count) ? &d->nodes[index] : NULL;
}

int gltf_node_parent(uint32_t handle, int node)
{
    cgltf_data* d = data_of(handle);
    cgltf_node* n = node_of(handle, node);
    return d && n && n->parent ? (int)(n->parent - d->nodes) : -1;
}

int gltf_node_child_count(uint32_t handle, int node)
{
    cgltf_node* n = node_of(handle, node);
    return n ? (int)n->children_count : 0;
}

int gltf_node_child(uint32_t handle, int node, int index)
{
    cgltf_data* d = data_of(handle);
    cgltf_node* n = node_of(handle, node);
    return d && n && IN(index, n->children_count) ? (int)(n->children[index] - d->nodes) : -1;
}

int gltf_node_mesh(uint32_t handle, int node)
{
    cgltf_data* d = data_of(handle);
    cgltf_node* n = node_of(handle, node);
    return d && n && n->mesh ? (int)(n->mesh - d->meshes) : -1;
}

/* Poids de morphing d'un nœud (ils remplacent ceux du maillage) ; 0 s'il n'en a pas. */
uint32_t gltf_node_weights(uint32_t handle, int node)
{
    cgltf_node* n = node_of(handle, node);
    return n ? weights_buffer(n->weights, n->weights_count) : 0;
}

int gltf_node_skin(uint32_t handle, int node)
{
    cgltf_data* d = data_of(handle);
    cgltf_node* n = node_of(handle, node);
    return d && n && n->skin ? (int)(n->skin - d->skins) : -1;
}

double gltf_node_matrix(uint32_t handle, int node, int index)
{
    cgltf_node* n = node_of(handle, node);
    if (!n || index < 0 || index > 15) return 0.0;
    float m[16];
    cgltf_node_transform_local(n, m);
    return m[index];
}

/* Un nœud n'a qu'une matrice ou qu'une position/rotation/échelle ; on décompose la matrice au besoin. */
static void node_trs(const cgltf_node* n, float t[3], float r[4], float s[3])
{
    t[0] = t[1] = t[2] = 0.0f;
    r[0] = r[1] = r[2] = 0.0f; r[3] = 1.0f;
    s[0] = s[1] = s[2] = 1.0f;
    if (n->has_matrix)
    {
        const float* m = n->matrix;
        t[0] = m[12]; t[1] = m[13]; t[2] = m[14];
        for (int c = 0; c < 3; ++c)
        {
            float len = sqrtf(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] + m[c * 4 + 2] * m[c * 4 + 2]);
            s[c] = len;
        }
        if (s[0] > 0 && s[1] > 0 && s[2] > 0)
        {
            float x0 = m[0] / s[0], y1 = m[5] / s[1], z2 = m[10] / s[2];
            float trace = x0 + y1 + z2;
            if (trace > 0.0f)
            {
                float k = sqrtf(trace + 1.0f) * 2.0f;
                r[3] = 0.25f * k;
                r[0] = (m[6] / s[1] - m[9] / s[2]) / k;
                r[1] = (m[8] / s[2] - m[2] / s[0]) / k;
                r[2] = (m[1] / s[0] - m[4] / s[1]) / k;
            }
            else if (x0 > y1 && x0 > z2)
            {
                float k = sqrtf(1.0f + x0 - y1 - z2) * 2.0f;
                r[3] = (m[6] / s[1] - m[9] / s[2]) / k;
                r[0] = 0.25f * k;
                r[1] = (m[4] / s[1] + m[1] / s[0]) / k;
                r[2] = (m[8] / s[2] + m[2] / s[0]) / k;
            }
            else if (y1 > z2)
            {
                float k = sqrtf(1.0f + y1 - x0 - z2) * 2.0f;
                r[3] = (m[8] / s[2] - m[2] / s[0]) / k;
                r[0] = (m[4] / s[1] + m[1] / s[0]) / k;
                r[1] = 0.25f * k;
                r[2] = (m[9] / s[2] + m[6] / s[1]) / k;
            }
            else
            {
                float k = sqrtf(1.0f + z2 - x0 - y1) * 2.0f;
                r[3] = (m[1] / s[0] - m[4] / s[1]) / k;
                r[0] = (m[8] / s[2] + m[2] / s[0]) / k;
                r[1] = (m[9] / s[2] + m[6] / s[1]) / k;
                r[2] = 0.25f * k;
            }
        }
        return;
    }
    if (n->has_translation) memcpy(t, n->translation, sizeof(float) * 3);
    if (n->has_rotation) memcpy(r, n->rotation, sizeof(float) * 4);
    if (n->has_scale) memcpy(s, n->scale, sizeof(float) * 3);
}

double gltf_node_translation(uint32_t handle, int node, int c)
{
    cgltf_node* n = node_of(handle, node);
    float t[3], r[4], s[3];
    if (!n || c < 0 || c > 2) return 0.0;
    node_trs(n, t, r, s);
    return t[c];
}

double gltf_node_rotation(uint32_t handle, int node, int c)
{
    cgltf_node* n = node_of(handle, node);
    float t[3], r[4], s[3];
    if (!n || c < 0 || c > 3) return 0.0;
    node_trs(n, t, r, s);
    return r[c];
}

double gltf_node_scale(uint32_t handle, int node, int c)
{
    cgltf_node* n = node_of(handle, node);
    float t[3], r[4], s[3];
    if (!n || c < 0 || c > 2) return 1.0;
    node_trs(n, t, r, s);
    return s[c];
}

static cgltf_skin* skin_of(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    return d && IN(index, d->skins_count) ? &d->skins[index] : NULL;
}

int gltf_skin_joint_count(uint32_t handle, int skin)
{
    cgltf_skin* s = skin_of(handle, skin);
    return s ? (int)s->joints_count : 0;
}

int gltf_skin_joint(uint32_t handle, int skin, int index)
{
    cgltf_data* d = data_of(handle);
    cgltf_skin* s = skin_of(handle, skin);
    return d && s && IN(index, s->joints_count) ? (int)(s->joints[index] - d->nodes) : -1;
}

uint32_t gltf_skin_inverse_bind(uint32_t handle, int skin)
{
    cgltf_skin* s = skin_of(handle, skin);
    if (!s) return 0;
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_FLOAT, 16, (int)s->joints_count);
    if (!out_handle) return 0;
    float* out = (float*)buf_get(out_handle)->data;
    cgltf_size total = s->joints_count * 16;
    if (s->inverse_bind_matrices && cgltf_accessor_unpack_floats(s->inverse_bind_matrices, out, total) == total) return out_handle;
    for (cgltf_size j = 0; j < s->joints_count; ++j)
    {
        memset(out + j * 16, 0, sizeof(float) * 16);
        out[j * 16] = out[j * 16 + 5] = out[j * 16 + 10] = out[j * 16 + 15] = 1.0f;
    }
    return out_handle;
}

/* ---------- animations ---------- */

static cgltf_animation* animation_of(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    return d && IN(index, d->animations_count) ? &d->animations[index] : NULL;
}

static cgltf_animation_channel* channel_of(uint32_t handle, int animation, int channel)
{
    cgltf_animation* a = animation_of(handle, animation);
    return a && IN(channel, a->channels_count) ? &a->channels[channel] : NULL;
}

double gltf_anim_duration(uint32_t handle, int animation)
{
    cgltf_animation* a = animation_of(handle, animation);
    float longest = 0.0f;
    if (!a) return 0.0;
    for (cgltf_size i = 0; i < a->samplers_count; ++i)
    {
        const cgltf_accessor* input = a->samplers[i].input;
        float last = 0.0f;
        if (input && input->count && cgltf_accessor_read_float(input, input->count - 1, &last, 1) && last > longest) longest = last;
    }
    return longest;
}

int gltf_anim_channel_count(uint32_t handle, int animation)
{
    cgltf_animation* a = animation_of(handle, animation);
    return a ? (int)a->channels_count : 0;
}

int gltf_anim_channel_node(uint32_t handle, int animation, int channel)
{
    cgltf_data* d = data_of(handle);
    cgltf_animation_channel* c = channel_of(handle, animation, channel);
    return d && c && c->target_node ? (int)(c->target_node - d->nodes) : -1;
}

int gltf_anim_channel_path(uint32_t handle, int animation, int channel)
{
    cgltf_animation_channel* c = channel_of(handle, animation, channel);
    return c ? (int)c->target_path - 1 : -1;
}

int gltf_anim_channel_interpolation(uint32_t handle, int animation, int channel)
{
    cgltf_animation_channel* c = channel_of(handle, animation, channel);
    return c && c->sampler ? (int)c->sampler->interpolation : 0;
}

static uint32_t unpack_accessor(const cgltf_accessor* accessor)
{
    if (!accessor) return 0;
    cgltf_size components = cgltf_num_components(accessor->type);
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_FLOAT, (int)components, (int)accessor->count);
    if (!out_handle) return 0;
    cgltf_size total = accessor->count * components;
    if (cgltf_accessor_unpack_floats(accessor, (float*)buf_get(out_handle)->data, total) != total)
    {
        set_error("accesseur illisible", NULL);
        gltf_buf_free(out_handle);
        return 0;
    }
    return out_handle;
}

uint32_t gltf_anim_channel_times(uint32_t handle, int animation, int channel)
{
    cgltf_animation_channel* c = channel_of(handle, animation, channel);
    return c && c->sampler ? unpack_accessor(c->sampler->input) : 0;
}

uint32_t gltf_anim_channel_values(uint32_t handle, int animation, int channel)
{
    cgltf_animation_channel* c = channel_of(handle, animation, channel);
    return c && c->sampler ? unpack_accessor(c->sampler->output) : 0;
}

/* ---------- meshoptimizer ---------- */

uint32_t gltf_opt_vertex_cache(uint32_t indices, int vertex_count)
{
    Buf* in = buf_get(indices);
    if (!in || in->kind != GLTF_BUF_UINT || in->stride != 1 || in->count % 3 != 0 || vertex_count < 0) return 0;
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_UINT, 1, in->count);
    if (!out_handle) return 0;
    meshopt_optimizeVertexCache((unsigned int*)buf_get(out_handle)->data, (const unsigned int*)in->data, (size_t)in->count, (size_t)vertex_count);
    return out_handle;
}

uint32_t gltf_opt_simplify(uint32_t indices, uint32_t positions, int target_index_count, double target_error)
{
    Buf* in = buf_get(indices);
    Buf* pos = buf_get(positions);
    last_simplify_error = 0.0;
    if (!in || in->kind != GLTF_BUF_UINT || in->stride != 1 || in->count % 3 != 0) return 0;
    if (!pos || pos->kind != GLTF_BUF_FLOAT || pos->stride != 3 || target_index_count < 0) return 0;
    uint32_t out_handle = gltf_buf_new(GLTF_BUF_UINT, 1, in->count);
    if (!out_handle) return 0;
    Buf* out = buf_get(out_handle);
    float error = 0.0f;
    size_t kept = meshopt_simplify((unsigned int*)out->data, (const unsigned int*)in->data, (size_t)in->count,
        (const float*)pos->data, (size_t)pos->count, sizeof(float) * 3, (size_t)target_index_count, (float)target_error, 0, &error);
    last_simplify_error = error;
    out->count = (int)kept; /* la mémoire reste celle de l'entrée, seule la longueur utile diminue */
    return out_handle;
}

double gltf_opt_last_error(void)
{
    return last_simplify_error;
}

/* ---------- scènes ---------- */

int gltf_scene_count(uint32_t handle)
{
    cgltf_data* d = data_of(handle);
    return d ? (int)d->scenes_count : 0;
}

int gltf_scene_default(uint32_t handle)
{
    cgltf_data* d = data_of(handle);
    cgltf_scene* scene = d ? default_scene(d) : NULL;
    return scene ? (int)(scene - d->scenes) : -1;
}

const char* gltf_scene_name(uint32_t handle, int scene)
{
    cgltf_data* d = data_of(handle);
    return d && IN(scene, d->scenes_count) && d->scenes[scene].name ? d->scenes[scene].name : "";
}

int gltf_scene_root_count(uint32_t handle, int scene)
{
    cgltf_data* d = data_of(handle);
    return d && IN(scene, d->scenes_count) ? (int)d->scenes[scene].nodes_count : 0;
}

int gltf_scene_root(uint32_t handle, int scene, int index)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(scene, d->scenes_count) || !IN(index, d->scenes[scene].nodes_count)) return -1;
    return (int)(d->scenes[scene].nodes[index] - d->nodes);
}

int gltf_skin_skeleton(uint32_t handle, int skin)
{
    cgltf_data* d = data_of(handle);
    cgltf_skin* s = skin_of(handle, skin);
    return d && s && s->skeleton ? (int)(s->skeleton - d->nodes) : -1;
}

/* ---------- caméras ---------- */

static cgltf_camera* camera_of(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    return d && IN(index, d->cameras_count) ? &d->cameras[index] : NULL;
}

int gltf_camera_count(uint32_t handle)
{
    cgltf_data* d = data_of(handle);
    return d ? (int)d->cameras_count : 0;
}

const char* gltf_camera_name(uint32_t handle, int camera)
{
    cgltf_camera* c = camera_of(handle, camera);
    return c && c->name ? c->name : "";
}

/* 0 perspective, 1 orthographique, -1 inconnue. */
int gltf_camera_type(uint32_t handle, int camera)
{
    cgltf_camera* c = camera_of(handle, camera);
    if (!c) return -1;
    if (c->type == cgltf_camera_type_perspective) return 0;
    return c->type == cgltf_camera_type_orthographic ? 1 : -1;
}

double gltf_camera_value(uint32_t handle, int camera, int field)
{
    cgltf_camera* c = camera_of(handle, camera);
    if (!c) return 0.0;
    if (c->type == cgltf_camera_type_perspective)
    {
        const cgltf_camera_perspective* p = &c->data.perspective;
        switch (field)
        {
        case 0: return p->yfov;
        case 1: return p->has_aspect_ratio ? p->aspect_ratio : 0.0;
        case 2: return p->znear;
        case 3: return p->has_zfar ? p->zfar : 0.0;
        default: return 0.0;
        }
    }
    if (c->type == cgltf_camera_type_orthographic)
    {
        const cgltf_camera_orthographic* o = &c->data.orthographic;
        switch (field)
        {
        case 2: return o->znear;
        case 3: return o->zfar;
        case 4: return o->xmag;
        case 5: return o->ymag;
        default: return 0.0;
        }
    }
    return 0.0;
}

int gltf_node_camera(uint32_t handle, int node)
{
    cgltf_data* d = data_of(handle);
    cgltf_node* n = node_of(handle, node);
    return d && n && n->camera ? (int)(n->camera - d->cameras) : -1;
}

/* ---------- lumières (KHR_lights_punctual) ---------- */

static cgltf_light* light_of(uint32_t handle, int index)
{
    cgltf_data* d = data_of(handle);
    return d && IN(index, d->lights_count) ? &d->lights[index] : NULL;
}

int gltf_light_count(uint32_t handle)
{
    cgltf_data* d = data_of(handle);
    return d ? (int)d->lights_count : 0;
}

const char* gltf_light_name(uint32_t handle, int light)
{
    cgltf_light* l = light_of(handle, light);
    return l && l->name ? l->name : "";
}

/* 0 directionnelle, 1 ponctuelle, 2 projecteur, -1 inconnue. */
int gltf_light_type(uint32_t handle, int light)
{
    cgltf_light* l = light_of(handle, light);
    return l && l->type != cgltf_light_type_invalid && l->type < cgltf_light_type_max_enum ? (int)l->type - 1 : -1;
}

double gltf_light_color(uint32_t handle, int light, int component)
{
    cgltf_light* l = light_of(handle, light);
    return l && component >= 0 && component < 3 ? l->color[component] : 1.0;
}

/* field : 0 intensité, 1 portée (0 = infinie), 2 angle intérieur du cône, 3 angle extérieur. */
double gltf_light_value(uint32_t handle, int light, int field)
{
    cgltf_light* l = light_of(handle, light);
    if (!l) return 0.0;
    switch (field)
    {
    case 0: return l->intensity;
    case 1: return l->range;
    case 2: return l->spot_inner_cone_angle;
    case 3: return l->spot_outer_cone_angle;
    default: return 0.0;
    }
}

int gltf_node_light(uint32_t handle, int node)
{
    cgltf_data* d = data_of(handle);
    cgltf_node* n = node_of(handle, node);
    return d && n && n->light ? (int)(n->light - d->lights) : -1;
}

/* ---------- échantillonneurs et formats d'image alternatifs ---------- */

int gltf_sampler_count(uint32_t handle)
{
    cgltf_data* d = data_of(handle);
    return d ? (int)d->samplers_count : 0;
}

int gltf_texture_sampler(uint32_t handle, int texture)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(texture, d->textures_count) || !d->textures[texture].sampler) return -1;
    return (int)(d->textures[texture].sampler - d->samplers);
}

/* field : 0 filtre d'agrandissement, 1 filtre de réduction, 2 enveloppe S, 3 enveloppe T. Valeurs OpenGL brutes
   (9728 nearest, 9729 linear, 10497 repeat, 33071 clamp, 33648 miroir) ; 0 si non précisé. */
int gltf_sampler_value(uint32_t handle, int sampler, int field)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(sampler, d->samplers_count)) return 0;
    const cgltf_sampler* s = &d->samplers[sampler];
    switch (field)
    {
    case 0: return (int)s->mag_filter;
    case 1: return (int)s->min_filter;
    case 2: return (int)s->wrap_s;
    case 3: return (int)s->wrap_t;
    default: return 0;
    }
}

/* kind : 0 KHR_texture_basisu, 1 EXT_texture_webp. Indice de l'image, ou -1. */
int gltf_texture_alt_image(uint32_t handle, int texture, int kind)
{
    cgltf_data* d = data_of(handle);
    if (!d || !IN(texture, d->textures_count)) return -1;
    const cgltf_texture* t = &d->textures[texture];
    if (kind == 0 && t->has_basisu && t->basisu_image) return (int)(t->basisu_image - d->images);
    if (kind == 1 && t->has_webp && t->webp_image) return (int)(t->webp_image - d->images);
    return -1;
}

/* ---------- matériaux : compléments ---------- */

double gltf_mat_normal_scale(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m ? m->normal_texture.scale : 1.0;
}

double gltf_mat_occlusion_strength(uint32_t handle, int material)
{
    cgltf_material* m = material_of(handle, material);
    return m ? m->occlusion_texture.scale : 1.0;
}

/* Textures des extensions, emplacements 5 et plus. */
static const cgltf_texture_view* ext_view_of(cgltf_material* m, int slot)
{
    switch (slot)
    {
    case 5: return m->has_clearcoat ? &m->clearcoat.clearcoat_texture : NULL;
    case 6: return m->has_clearcoat ? &m->clearcoat.clearcoat_roughness_texture : NULL;
    case 7: return m->has_clearcoat ? &m->clearcoat.clearcoat_normal_texture : NULL;
    case 8: return m->has_transmission ? &m->transmission.transmission_texture : NULL;
    case 9: return m->has_specular ? &m->specular.specular_texture : NULL;
    case 10: return m->has_specular ? &m->specular.specular_color_texture : NULL;
    case 11: return m->has_sheen ? &m->sheen.sheen_color_texture : NULL;
    case 12: return m->has_sheen ? &m->sheen.sheen_roughness_texture : NULL;
    case 13: return m->has_volume ? &m->volume.thickness_texture : NULL;
    case 14: return m->has_iridescence ? &m->iridescence.iridescence_texture : NULL;
    case 15: return m->has_iridescence ? &m->iridescence.iridescence_thickness_texture : NULL;
    case 16: return m->has_anisotropy ? &m->anisotropy.anisotropy_texture : NULL;
    default: return NULL;
    }
}

/* Comme gltf_mat_texture pour les emplacements d'extension 5 à 16. */
int gltf_mat_ext_texture(uint32_t handle, int material, int slot)
{
    cgltf_data* d = data_of(handle);
    cgltf_material* m = material_of(handle, material);
    const cgltf_texture_view* v = m ? ext_view_of(m, slot) : NULL;
    return d && v && v->texture ? (int)(v->texture - d->textures) : -1;
}

int gltf_mat_ext_texcoord(uint32_t handle, int material, int slot)
{
    cgltf_material* m = material_of(handle, material);
    return view_texcoord(m ? ext_view_of(m, slot) : NULL);
}

static const cgltf_texture_view* any_view_of(cgltf_material* m, int slot)
{
    return slot >= 5 ? ext_view_of(m, slot) : view_of(m, slot);
}

/* KHR_texture_transform d'un emplacement (0 à 16). field : 0 décalage x, 1 décalage y, 2 rotation, 3 échelle x,
   4 échelle y, 5 jeu de coordonnées forcé (-1 si aucun). Identité si l'emplacement n'a pas de transformation. */
double gltf_mat_tex_transform(uint32_t handle, int material, int slot, int field)
{
    cgltf_material* m = material_of(handle, material);
    const cgltf_texture_view* v = m ? any_view_of(m, slot) : NULL;
    int has = v && v->texture && v->has_transform;
    switch (field)
    {
    case 0: return has ? v->transform.offset[0] : 0.0;
    case 1: return has ? v->transform.offset[1] : 0.0;
    case 2: return has ? v->transform.rotation : 0.0;
    case 3: return has ? v->transform.scale[0] : 1.0;
    case 4: return has ? v->transform.scale[1] : 1.0;
    case 5: return has && v->transform.has_texcoord ? v->transform.texcoord : -1;
    default: return 0.0;
    }
}

/* ext : 0 emissive_strength, 1 ior, 2 clearcoat, 3 transmission, 4 specular, 5 sheen, 6 volume, 7 iridescence,
   8 anisotropy, 9 dispersion. */
int gltf_mat_has_ext(uint32_t handle, int material, int ext)
{
    cgltf_material* m = material_of(handle, material);
    if (!m) return 0;
    switch (ext)
    {
    case 0: return m->has_emissive_strength;
    case 1: return m->has_ior;
    case 2: return m->has_clearcoat;
    case 3: return m->has_transmission;
    case 4: return m->has_specular;
    case 5: return m->has_sheen;
    case 6: return m->has_volume;
    case 7: return m->has_iridescence;
    case 8: return m->has_anisotropy;
    case 9: return m->has_dispersion;
    default: return 0;
    }
}

/* Valeur d'une extension ; sans l'extension, la valeur par défaut de la spec (emissive_strength 1, ior 1,5,
   specular 1, specular color 1, iridescence ior 1,3, épaisseur max 400, le reste 0). param :
   0 emissive_strength, 1 ior, 2 clearcoat, 3 clearcoat roughness, 4 transmission, 5 specular, 6-8 specular color,
   9-11 sheen color, 12 sheen roughness, 13 thickness, 14 attenuation distance (0 = infinie), 15-17 attenuation
   color, 18 iridescence, 19 iridescence ior, 20 épaisseur min, 21 épaisseur max, 22 anisotropy strength,
   23 anisotropy rotation, 24 dispersion. */
double gltf_mat_param(uint32_t handle, int material, int param)
{
    cgltf_material* m = material_of(handle, material);
    if (!m) return 0.0;
    if (param >= 6 && param <= 8) return m->has_specular ? m->specular.specular_color_factor[param - 6] : 1.0;
    if (param >= 9 && param <= 11) return m->has_sheen ? m->sheen.sheen_color_factor[param - 9] : 0.0;
    if (param >= 15 && param <= 17) return m->has_volume ? m->volume.attenuation_color[param - 15] : 1.0;
    switch (param)
    {
    case 0: return m->has_emissive_strength ? m->emissive_strength.emissive_strength : 1.0;
    case 1: return m->has_ior ? m->ior.ior : 1.5;
    case 2: return m->has_clearcoat ? m->clearcoat.clearcoat_factor : 0.0;
    case 3: return m->has_clearcoat ? m->clearcoat.clearcoat_roughness_factor : 0.0;
    case 4: return m->has_transmission ? m->transmission.transmission_factor : 0.0;
    case 5: return m->has_specular ? m->specular.specular_factor : 1.0;
    case 12: return m->has_sheen ? m->sheen.sheen_roughness_factor : 0.0;
    case 13: return m->has_volume ? m->volume.thickness_factor : 0.0;
    case 14: return m->has_volume && m->volume.attenuation_distance < 1e30 ? m->volume.attenuation_distance : 0.0;
    case 18: return m->has_iridescence ? m->iridescence.iridescence_factor : 0.0;
    case 19: return m->has_iridescence ? m->iridescence.iridescence_ior : 1.3;
    case 20: return m->has_iridescence ? m->iridescence.iridescence_thickness_min : 100.0;
    case 21: return m->has_iridescence ? m->iridescence.iridescence_thickness_max : 400.0;
    case 22: return m->has_anisotropy ? m->anisotropy.anisotropy_strength : 0.0;
    case 23: return m->has_anisotropy ? m->anisotropy.anisotropy_rotation : 0.0;
    case 24: return m->has_dispersion ? m->dispersion.dispersion : 0.0;
    default: return 0.0;
    }
}
