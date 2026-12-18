/*
 * Couche fine entre RGL et cgltf + meshoptimizer. RGL ne voit que des numéros (0 = invalide) :
 *   - un document glTF chargé (gltf_load) ;
 *   - des tampons de nombres (flottants, entiers 32 bits ou octets) que la couche possède.
 * Les indices (maillage, matériau, nœud…) sont ceux du fichier glTF ; -1 dit « aucun ».
 * À appeler depuis un seul thread.
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Le dernier message d'erreur de cette couche. */
const char* gltf_error(void);

/* Charge un .gltf ou un .glb, ses tampons, vérifie le fichier et décompresse EXT_meshopt_compression. 0 en cas d'échec. */
uint32_t gltf_load(const char* path);
void gltf_free(uint32_t doc);

/* Genres de nom pour gltf_name / gltf_count. */
#define GLTF_MESH 0
#define GLTF_MATERIAL 1
#define GLTF_TEXTURE 2
#define GLTF_IMAGE 3
#define GLTF_NODE 4
#define GLTF_SKIN 5
#define GLTF_ANIMATION 6
int gltf_count(uint32_t doc, int kind);
const char* gltf_name(uint32_t doc, int kind, int index);

/* Scène : nœuds racines de la scène par défaut. */
int gltf_root_count(uint32_t doc);
int gltf_root(uint32_t doc, int index);

/* Tampons de nombres. stride = nombre de composantes par élément ; index = élément * stride + composante. */
#define GLTF_BUF_FLOAT 0
#define GLTF_BUF_UINT 1
#define GLTF_BUF_BYTE 2
uint32_t gltf_buf_new(int kind, int stride, int count);
void gltf_buf_free(uint32_t buf);
int gltf_buf_count(uint32_t buf);
int gltf_buf_stride(uint32_t buf);
double gltf_buf_float(uint32_t buf, int index);
uint32_t gltf_buf_uint(uint32_t buf, int index);
void gltf_buf_set_float(uint32_t buf, int index, double value);
void gltf_buf_set_uint(uint32_t buf, int index, uint32_t value);

/* Maillages. Une primitive = un appel de dessin. */
int gltf_primitive_count(uint32_t doc, int mesh);
/* Mode glTF : 0 points, 1 lignes, 2 boucle, 3 bande de lignes, 4 triangles, 5 bande, 6 éventail ; -1 si invalide. */
int gltf_prim_mode(uint32_t doc, int mesh, int prim);
int gltf_prim_material(uint32_t doc, int mesh, int prim);
/* Attributs : 1 position (3), 2 normale (3), 3 tangente (4), 4 coordonnée de texture (2), 5 couleur (4),
   6 joints (4, entiers), 7 poids (4). 0 si la primitive n'a pas cet attribut. */
uint32_t gltf_prim_attribute(uint32_t doc, int mesh, int prim, int attribute, int set);
/* Indices (entiers 32 bits) ; générés (0, 1, 2…) si la primitive n'est pas indexée. Bandes et éventails de
   triangles sont rendus en liste de triangles, bandes et boucles de lignes en liste de lignes. */
uint32_t gltf_prim_indices(uint32_t doc, int mesh, int prim);

/* Morphing. Les déplacements s'ajoutent aux attributs de base, pondérés par les poids. `attribute` : 1 position,
   2 normale, 3 tangente (3 composantes chacune). */
int gltf_prim_target_count(uint32_t doc, int mesh, int prim);
uint32_t gltf_prim_target_attribute(uint32_t doc, int mesh, int prim, int target, int attribute);
/* Poids par défaut d'un maillage (0 s'il n'en a pas, donc tous nuls) et nom d'une cible ("" sinon). */
uint32_t gltf_mesh_weights(uint32_t doc, int mesh);
const char* gltf_mesh_target_name(uint32_t doc, int mesh, int target);

/* Matériaux. Emplacements de texture : 0 couleur de base, 1 métal/rugosité (ORM), 2 normale, 3 occlusion, 4 émissif. */
double gltf_mat_base_color(uint32_t doc, int material, int component);
double gltf_mat_metallic(uint32_t doc, int material);
double gltf_mat_roughness(uint32_t doc, int material);
double gltf_mat_emissive(uint32_t doc, int material, int component);
/* 0 opaque, 1 masque (découpe), 2 transparent. */
int gltf_mat_alpha_mode(uint32_t doc, int material);
double gltf_mat_alpha_cutoff(uint32_t doc, int material);
int gltf_mat_double_sided(uint32_t doc, int material);
int gltf_mat_unlit(uint32_t doc, int material);
int gltf_mat_texture(uint32_t doc, int material, int slot);
int gltf_mat_texcoord(uint32_t doc, int material, int slot);
int gltf_texture_image(uint32_t doc, int texture);
/* Chemin relatif de l'image, vide si elle est enfermée dans le fichier. */
const char* gltf_image_uri(uint32_t doc, int image);
const char* gltf_image_mime(uint32_t doc, int image);
/* Octets d'une image enfermée dans le fichier (0 si elle est dans un fichier à part). */
uint32_t gltf_image_bytes(uint32_t doc, int image);

/* Nœuds. La matrice locale a 16 composantes, rangées par colonnes. */
int gltf_node_parent(uint32_t doc, int node);
int gltf_node_child_count(uint32_t doc, int node);
int gltf_node_child(uint32_t doc, int node, int index);
int gltf_node_mesh(uint32_t doc, int node);
/* Poids de morphing du nœud (remplacent ceux du maillage) ; 0 s'il n'en a pas. */
uint32_t gltf_node_weights(uint32_t doc, int node);
int gltf_node_skin(uint32_t doc, int node);
double gltf_node_matrix(uint32_t doc, int node, int index);
/* Position, rotation (quaternion x y z w) et échelle ; valeurs neutres si le nœud n'a que sa matrice. */
double gltf_node_translation(uint32_t doc, int node, int component);
double gltf_node_rotation(uint32_t doc, int node, int component);
double gltf_node_scale(uint32_t doc, int node, int component);

/* Squelettes. */
int gltf_skin_joint_count(uint32_t doc, int skin);
int gltf_skin_joint(uint32_t doc, int skin, int index);
/* Matrices inverses de la pose de base : tampon de flottants, 16 par os (identité si le fichier n'en donne pas). */
uint32_t gltf_skin_inverse_bind(uint32_t doc, int skin);

/* Animations. Chemin : 0 translation, 1 rotation, 2 échelle, 3 poids de morphing.
   Interpolation : 0 linéaire, 1 palier, 2 spline cubique (3 valeurs par instant : tangente, valeur, tangente). */
double gltf_anim_duration(uint32_t doc, int animation);
int gltf_anim_channel_count(uint32_t doc, int animation);
int gltf_anim_channel_node(uint32_t doc, int animation, int channel);
int gltf_anim_channel_path(uint32_t doc, int animation, int channel);
int gltf_anim_channel_interpolation(uint32_t doc, int animation, int channel);
uint32_t gltf_anim_channel_times(uint32_t doc, int animation, int channel);
uint32_t gltf_anim_channel_values(uint32_t doc, int animation, int channel);

/* meshoptimizer. Chaque fonction rend un nouveau tampon (0 en cas d'échec). */
/* Réordonne les triangles pour le cache de sommets du processeur graphique. */
uint32_t gltf_opt_vertex_cache(uint32_t indices, int vertex_count);
/* Réduit le nombre de triangles (niveaux de détail). `positions` : tampon de flottants à 3 composantes. L'erreur relative obtenue se lit avec gltf_opt_last_error. */
uint32_t gltf_opt_simplify(uint32_t indices, uint32_t positions, int target_index_count, double target_error);
double gltf_opt_last_error(void);

/* Scènes (la scène par défaut reste celle de gltf_root) et squelette racine d'une peau (-1 si aucun). */
int gltf_scene_count(uint32_t doc);
int gltf_scene_default(uint32_t doc);
const char* gltf_scene_name(uint32_t doc, int scene);
int gltf_scene_root_count(uint32_t doc, int scene);
int gltf_scene_root(uint32_t doc, int scene, int index);
int gltf_skin_skeleton(uint32_t doc, int skin);

/* Caméras. type : 0 perspective, 1 orthographique. field : 0 yfov, 1 ratio (0 si libre), 2 znear, 3 zfar
   (0 = infini en perspective), 4 xmag, 5 ymag. */
int gltf_camera_count(uint32_t doc);
const char* gltf_camera_name(uint32_t doc, int camera);
int gltf_camera_type(uint32_t doc, int camera);
double gltf_camera_value(uint32_t doc, int camera, int field);
int gltf_node_camera(uint32_t doc, int node);

/* Lumières (KHR_lights_punctual). type : 0 directionnelle, 1 ponctuelle, 2 projecteur. field : 0 intensité,
   1 portée (0 = infinie), 2 angle intérieur, 3 angle extérieur. */
int gltf_light_count(uint32_t doc);
const char* gltf_light_name(uint32_t doc, int light);
int gltf_light_type(uint32_t doc, int light);
double gltf_light_color(uint32_t doc, int light, int component);
double gltf_light_value(uint32_t doc, int light, int field);
int gltf_node_light(uint32_t doc, int node);

/* Échantillonneurs : field 0 filtre d'agrandissement, 1 filtre de réduction, 2 enveloppe S, 3 enveloppe T
   (valeurs OpenGL brutes, 0 si non précisé). Image alternative : kind 0 basisu, 1 webp ; -1 si aucune. */
int gltf_sampler_count(uint32_t doc);
int gltf_texture_sampler(uint32_t doc, int texture);
int gltf_sampler_value(uint32_t doc, int sampler, int field);
int gltf_texture_alt_image(uint32_t doc, int texture, int kind);

/* Matériaux, compléments. Emplacements d'extension (5 à 16) : 5 clearcoat, 6 clearcoat roughness, 7 clearcoat
   normale, 8 transmission, 9 specular, 10 specular color, 11 sheen color, 12 sheen roughness, 13 thickness,
   14 iridescence, 15 épaisseur d'iridescence, 16 anisotropie. Transformation de texture : slot 0 à 16,
   field 0-1 décalage, 2 rotation, 3-4 échelle, 5 jeu de coordonnées forcé (-1 si aucun). Extensions : voir
   gltf_mat_has_ext (0 emissive_strength, 1 ior, 2 clearcoat, 3 transmission, 4 specular, 5 sheen, 6 volume,
   7 iridescence, 8 anisotropy, 9 dispersion) et gltf_mat_param (valeur numérotée, défauts de la spec). */
double gltf_mat_normal_scale(uint32_t doc, int material);
double gltf_mat_occlusion_strength(uint32_t doc, int material);
int gltf_mat_ext_texture(uint32_t doc, int material, int slot);
int gltf_mat_ext_texcoord(uint32_t doc, int material, int slot);
double gltf_mat_tex_transform(uint32_t doc, int material, int slot, int field);
int gltf_mat_has_ext(uint32_t doc, int material, int ext);
double gltf_mat_param(uint32_t doc, int material, int param);

#ifdef __cplusplus
}
#endif
