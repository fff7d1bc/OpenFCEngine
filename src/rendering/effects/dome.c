/* Rings and weapon pulses share one procedural dome. Its apex and
   latitude strips are owned. Projection borrows the terrain buffers. */
#include "dome.h"
#include "rewrite_dome_layout.h"
#include "resources/game_pool.h"
#include "resources/native_lifetime.h"
#include "platform/records.h"
#include "gameplay/physics/rewrite_terrain_layout.h"
#include "math/native_vector.h"
#include "math/rewrite_angles.h"

static void vertex(uint32_t out,uint32_t x,uint32_t y,uint32_t z) {
    fc_set_u16(out,x);
    fc_set_u16(out+2,y);
    fc_set_u16(out+4,z);
}

static void build_vertices(uint32_t out,FcAreaMeshLayout mesh,int shaped) {
    vertex(out,0,shaped ? 2048 : 4096,0);
    out+=8;
    uint32_t height=2048,rise=2048/(1024/mesh.step);
    for (uint32_t latitude=mesh.step;latitude<=1024;latitude+=mesh.step) {
        uint32_t sine,cosine;
        fc_sincos(latitude,pc_quarter_wave(),&sine,&cosine);
        uint32_t radius=fc_shift_signed(sine,4);
        uint32_t y=fc_shift_signed(cosine,4);
        if (shaped) y=fc_shift_signed(y*height,12);
        for (uint32_t angle=0;angle<=512;angle+=mesh.step) {
            fc_sincos(angle,pc_quarter_wave(),&sine,&cosine);
            uint32_t x=fc_shift_signed(fc_shift_signed(sine,4)*radius,12);
            uint32_t z=fc_shift_signed(fc_shift_signed(cosine,4)*radius,12);
            vertex(out,x,y,z);
            out+=8;
        }
        height+=rise;
    }
}

static void face(uint32_t out,FcDomeFace value) {
    fc_set_u8(out,value.count);
    memcpy(fc_game_pointer(out+1),value.vertex,value.count);
}

static void build_faces(uint32_t out,FcAreaMeshLayout mesh) {
    for (unsigned i=1;i<mesh.rows;i++,out+=5)
        face(out,fc_dome_face(0,i,1));
    for (unsigned lower=mesh.rows+1;lower<mesh.vertices;lower+=mesh.rows)
        for (unsigned i=0;i<mesh.rows-1;i++,out+=5)
            face(out,fc_dome_face(lower+i-mesh.rows,lower+i,0));
}

uint32_t fc_create_dome(int16_t requested,uint8_t mode) {
    FcAreaMeshLayout mesh=fc_area_mesh_layout(requested);
    /* Face indices are stored as bytes. */
    if (mesh.vertices>UINT8_MAX+1u) return 0;
    uint32_t dome=fc_pool_alloc(PC_DOME_BYTES,1);
    if (!dome) return 0;
    fc_set_u16(dome+PC_DOME_VERTEX_COUNT,mesh.vertices);
    fc_set_u16(dome+PC_DOME_FACE_COUNT,mesh.faces);
    unsigned columns=mesh.columns-1;
    if (mode&FC_DOME_HALF_COLUMN_STEPS) columns>>=1;
    fc_set_u8(dome+PC_DOME_COLUMN_STEPS,columns);
    fc_set_u8(dome+PC_DOME_ROW_STEPS,mesh.rows-1);

    uint32_t vertices=fc_pool_alloc(8*mesh.vertices,1);
    fc_set_u32(dome+PC_DOME_VERTICES,vertices);
    if (!vertices) {
        fc_pool_free(dome);
        return 0;
    }
    uint32_t faces=fc_pool_alloc(5*mesh.faces,1);
    fc_set_u32(dome+PC_DOME_FACES,faces);
    if (!faces) {
        fc_pool_free(vertices);
        fc_pool_free(dome);
        return 0;
    }
    fc_set_u8(dome+PC_DOME_FLAGS,mode);
    fc_set_u32(dome+PC_DOME_POINTS,fc_get_u32(PC_TERRAIN_POINTS));
    fc_set_u32(dome+PC_DOME_MASKS,fc_get_u32(PC_DOME_MASK_BUFFER));
    build_vertices(vertices,mesh,mode&FC_DOME_SHAPED);
    build_faces(faces,mesh);
    return dome;
}

void fc_release_dome(uint32_t dome) {
    if (!dome) return;
    fc_pool_free(fc_get_u32(dome+PC_DOME_VERTICES));
    fc_pool_free(fc_get_u32(dome+PC_DOME_FACES));
    fc_pool_free(dome);
}
