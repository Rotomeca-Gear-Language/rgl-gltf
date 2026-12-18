/* Essai de la couche C, sans RGL. Lancé depuis tests/ : voir tests/run.sh. Rend 0 si tout passe. */
#include "../../shim/gltf_shim.h"
#include <stdio.h>
#include <string.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("  ECHEC ligne %d : %s\n", __LINE__, #c); fails++; } } while (0)
#define K "samples/khronos/"

static void indices(uint32_t d, int prim, int mode, int n, const unsigned* expected)
{
    uint32_t b = gltf_prim_indices(d, 0, prim);
    CHECK(gltf_prim_mode(d, 0, prim) == mode);
    CHECK(b && gltf_buf_count(b) == n);
    for (int i = 0; b && expected && i < n && i < gltf_buf_count(b); ++i) CHECK(gltf_buf_uint(b, i) == expected[i]);
}

int main(void)
{
    uint32_t d = gltf_load(K "MorphPrimitivesTest.gltf");
    CHECK(d);
    if (d) {
        CHECK(gltf_prim_mode(d, 0, 0) == 4);
        CHECK(gltf_prim_target_count(d, 0, 0) == 1 && gltf_prim_target_count(d, 0, 1) == 1);
        uint32_t t = gltf_prim_target_attribute(d, 0, 0, 0, 1);
        CHECK(t && gltf_buf_stride(t) == 3 && gltf_buf_count(t) > 0);
        uint32_t w = gltf_mesh_weights(d, 0);
        CHECK(w && gltf_buf_count(w) == 1 && gltf_buf_float(w, 0) == 0.5);
        gltf_free(d);
    }

    d = gltf_load(K "SimpleSkin.gltf");
    CHECK(d);
    if (d) {
        CHECK(gltf_skin_joint_count(d, 0) == 2);
        uint32_t ib = gltf_skin_inverse_bind(d, 0);
        CHECK(ib && gltf_buf_count(ib) == 2);
        uint32_t pos = gltf_prim_attribute(d, 0, 0, 1, 0), jn = gltf_prim_attribute(d, 0, 0, 6, 0);
        CHECK(pos && gltf_buf_count(pos) == 10);
        CHECK(jn && gltf_buf_stride(jn) == 4);
        CHECK(gltf_scene_count(d) == 1 && gltf_scene_default(d) == 0);
        CHECK(gltf_scene_root_count(d, 0) == gltf_root_count(d));
        CHECK(gltf_skin_skeleton(d, 0) == -1);
        CHECK(gltf_count(d, GLTF_ANIMATION) == 1);
        gltf_free(d);
    }

    d = gltf_load(K "Cameras.gltf");
    CHECK(d);
    if (d) {
        CHECK(gltf_camera_count(d) == 2);
        CHECK(gltf_camera_type(d, 0) == 0 && gltf_camera_type(d, 1) == 1);
        CHECK(gltf_camera_value(d, 0, 0) > 0.69 && gltf_camera_value(d, 0, 0) < 0.71);
        CHECK(gltf_camera_value(d, 1, 4) == 1.0 && gltf_camera_value(d, 1, 5) == 1.0);
        int found = 0;
        for (int n = 0; n < gltf_count(d, GLTF_NODE); ++n) if (gltf_node_camera(d, n) >= 0) found++;
        CHECK(found >= 1);
        gltf_free(d);
    }

    d = gltf_load(K "TextureTransformTest.gltf");
    CHECK(d);
    if (d) {
        int rotated = 0;
        for (int m = 0; m < gltf_count(d, GLTF_MATERIAL); ++m) if (gltf_mat_tex_transform(d, m, 0, 2) > 0.29) rotated++;
        CHECK(rotated >= 1);
        gltf_free(d);
    }

    d = gltf_load(K "LightsPunctualLamp.glb");
    CHECK(d);
    if (d) {
        CHECK(gltf_light_count(d) == 5 && gltf_light_type(d, 0) == 1 && gltf_light_value(d, 0, 0) == 15.0);
        int lit = 0;
        for (int n = 0; n < gltf_count(d, GLTF_NODE); ++n) if (gltf_node_light(d, n) >= 0) lit++;
        CHECK(lit >= 1);
        CHECK(gltf_mat_has_ext(d, 2, 3) && gltf_mat_param(d, 2, 4) > 0.0);
        CHECK(!gltf_mat_has_ext(d, 2, 2) && gltf_mat_param(d, 2, 1) == 1.5);
        CHECK(gltf_count(d, GLTF_IMAGE) == 7 && gltf_sampler_count(d) == 1);
        uint32_t b = gltf_image_bytes(d, 0);
        CHECK(b && gltf_buf_count(b) == 505404 && gltf_buf_uint(b, 0) == 0xff);
        CHECK(strcmp(gltf_image_mime(d, 0), "image/jpeg") == 0);
        gltf_free(d);
    }

    d = gltf_load("samples/modes.gltf");
    CHECK(d);
    if (d) {
        const unsigned strip[] = {0,1,2, 2,1,3, 2,3,4}, fan[] = {0,1,2, 0,2,3, 0,3,4},
                       loop[] = {0,1,1,2,2,3,3,4,4,0}, lines[] = {0,1,1,2,2,3,3,4}, points[] = {0,1,2,3,4};
        indices(d, 0, 5, 9, strip);
        indices(d, 1, 6, 9, fan);
        indices(d, 2, 2, 10, loop);
        indices(d, 3, 3, 8, lines);
        indices(d, 4, 0, 5, points);
        gltf_free(d);
    }

    d = gltf_load("samples/extras.gltf");
    CHECK(d);
    if (d) {
        uint32_t nw = gltf_node_weights(d, 0), mw = gltf_mesh_weights(d, 0);
        CHECK(nw && gltf_buf_float(nw, 0) == 0.25);
        CHECK(mw && gltf_buf_float(mw, 0) == 0.75);
        CHECK(strcmp(gltf_mesh_target_name(d, 0, 0), "souriant") == 0 && gltf_mesh_target_name(d, 0, 5)[0] == 0);
        CHECK(gltf_texture_alt_image(d, 1, 0) == 1 && gltf_texture_alt_image(d, 1, 1) == 2 && gltf_texture_alt_image(d, 0, 0) == -1);
        CHECK(gltf_texture_sampler(d, 0) == 0 && gltf_texture_sampler(d, 1) == -1);
        CHECK(gltf_sampler_value(d, 0, 0) == 9729 && gltf_sampler_value(d, 0, 1) == 9987);
        CHECK(gltf_sampler_value(d, 0, 2) == 33071 && gltf_sampler_value(d, 0, 3) == 33648);
        CHECK(gltf_mat_normal_scale(d, 0) > 0.79 && gltf_mat_normal_scale(d, 0) < 0.81);
        CHECK(gltf_mat_occlusion_strength(d, 0) > 0.59 && gltf_mat_occlusion_strength(d, 0) < 0.61);
        CHECK(gltf_mat_ext_texture(d, 0, 5) == 1 && gltf_mat_ext_texture(d, 0, 6) == -1 && gltf_mat_ext_texcoord(d, 0, 5) == 1);
        CHECK(gltf_mat_texcoord(d, 0, 0) == 1); /* KHR_texture_transform force le jeu */
        CHECK(gltf_mat_texcoord(d, 0, 2) == 0);
        CHECK(gltf_mat_tex_transform(d, 0, 0, 5) == 1.0 && gltf_mat_tex_transform(d, 0, 2, 5) == -1.0);
        CHECK(gltf_mat_tex_transform(d, 0, 0, 3) == 2.0 && gltf_mat_tex_transform(d, 0, 2, 3) == 1.0);
        gltf_free(d);
    }

    CHECK(gltf_load("samples/n-existe-pas.gltf") == 0);
    CHECK(strlen(gltf_error()) > 0);

    printf("%s : %d échec(s)\n", fails ? "ÉCHEC" : "C : tout passe", fails);
    return fails != 0;
}
