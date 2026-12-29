#include <assert.h>
#include <stdio.h>
#include "platform/records.h"
#include "rendering/opengl/shadow.h"
#include "rendering/rewrite_draw_layout.h"
#include "rendering/opengl/occlusion.h"
#include "rendering/opengl/local_lights.h"
#include "rendering/effects/native_effectsvc.h"
#include "rendering/effects/native_ribbon.h"
#include "rendering/effects/rewrite_ribbon_layout.h"
#include "rendering/effects/rewrite_sprite_layout.h"
#include "rendering/view/rewrite_view_layout.h"
/* A linked observer can stop between collects. The live renderer takes
   a single snapshot after the last admitted draw. */
void real_shadow_begin(uint32_t z,uint32_t x,uint32_t table);
void real_shadow_section(uint32_t samples,uint32_t points,uint32_t origin);
void real_shadow_face(uint32_t packet,uint32_t a,uint32_t b,uint32_t c,uint32_t d);
void real_shadow_cast(uint32_t model,const uint32_t world[5][3],
                      uint32_t floor,uint32_t support,uint32_t intensity);
void real_light_emit(enum fc_light_kind kind,struct fc_light_position position,
                     int radius,uint32_t color);
void real_light_trail(uint32_t owner,struct fc_light_position tip,uint32_t color,uint32_t first);
void real_light_sprite(uint32_t node,uint32_t row,uint32_t column);
const struct fc_occlusion_pass *real_occlusion_prepare(int expanded);
const struct fc_terrain_pass *real_terrain_prepare(int expanded,struct fc_terrain_pass *out);
const struct fc_fire_pass *real_fire_prepare(int expanded,struct fc_fire_pass *out);
const struct fc_light_pass *real_lights_prepare(struct fc_light_pass *out);
const struct fc_shadow_pass *real_shadow_prepare(int expanded,unsigned tick,struct fc_shadow_pass *out);
static struct fc_overlays view;
#define fc_terrain_prepare(w) real_terrain_prepare(w,&view.terrain)
#define fc_lights_prepare() real_lights_prepare(&view.lights)
#define fc_fire_prepare(w) real_fire_prepare(w,&view.fire)
#define fc_shadow_prepare(w,n) real_shadow_prepare(w,n,&view.shadows)

FcRecordPage fc_record_pages[FC_RECORD_PAGES];
static uint8_t records[0x520000];
static int auxiliary;
static struct fc_occlusion_list lifts[2];
const struct fc_occlusion_list *fc_wide_occluders(int expanded){return &lifts[expanded];}
int fc_scene_capturing(void){return 1;}
int fc_wide_running(void){return auxiliary;}
uint32_t fc_wide_address(uint32_t p){return p+0x10000;}
enum { B=0x11000, H=0x13000, M=0x16000,
       T=0x18000, P=0x20000, F=0x30000 };
static void terrain(int layers,int bad) {
 real_shadow_begin(3,4,T);real_shadow_section(H,B,T+8);
 for(int i=0;i<layers;i++){
  int corner[]={0,3,54,51}; unsigned pt[4];
  for(int j=0;j<4;j++) {
   unsigned k=corner[j]+i;
   fc_set_u8(H+12+k,i?32:(j<2?0:8));
   pt[j]=B+8*k;
   fc_set_u16(pt[j]+4,1234);
  }
  real_shadow_face(P+i*56,pt[0]+bad,pt[1],pt[2],pt[3]);
 }
}
static void lift_terrain(int wide) {
 auxiliary=wide;
 terrain(1,0); /* ramp */
 for(unsigned i=0;i<2;i++){
  unsigned step=i?51:3,corner[]={0,1,1+step,step},pt[4];
  for(unsigned j=0;j<4;j++){
   pt[j]=B+8*corner[j];
   fc_set_u8(H+12+corner[j],(j==1||j==2)?24:0);
   fc_set_u16(pt[j]+4,2000+wide*100+i*10+j);
  }
  real_shadow_face(P+(i+1)*56,pt[0],pt[1],pt[2],pt[3]);
 }
 auxiliary=0;
}
static void lift_tags(void) {
 for(int w=0;w<2;w++){
  lift_terrain(0);
  if(w)lift_terrain(1);
  uint32_t base=w?fc_wide_address(P):P;
  assert(!real_occlusion_prepare(w));
  const struct fc_terrain_pass *surface=fc_terrain_prepare(w);
  assert(surface && surface->base==base && surface->count==3 && surface->faces[0].count==4);
  assert(surface->faces[0].p[2].y==2048 && surface->faces[2].p[1].depth==2011+w*100);
  if(!w)assert(!fc_terrain_prepare(1));
  lifts[w].count=1;
  lifts[w].face[0]=(struct fc_occlusion_face){base+4*56,{{3010,3020,3030,3040},0,OCC_DECK}};
  const struct fc_occlusion_pass *p=real_occlusion_prepare(w);
  assert(p && p->base==base && p->tags[1].role==OCC_WALL && p->tags[2].role==OCC_WALL);
  assert(p->tags[4].role==OCC_DECK);
  for(int j=0;j<4;j++){
   assert(!p->tags[0].depth[j] && !p->tags[3].depth[j]);
   assert(p->tags[1].depth[j]==2000+w*100+j && p->tags[2].depth[j]==2010+w*100+j);
   assert(p->tags[4].depth[j]==3010+10*j);
  }
  lifts[w].face[0].packet=base+2*56;
  assert(!real_occlusion_prepare(w)); /* a lift cannot alias the terrain */
  lifts[w].face[0].packet=base+4*56+1;
  assert(!real_occlusion_prepare(w));
  lifts[w].face[0].packet=base+4*56;
  assert(!fc_shadow_prepare(w,100) && !real_occlusion_prepare(w)); /* no casters, epoch closed */
  assert(!fc_terrain_prepare(w));
  lifts[w].count=0;
 }
 puts("PASS fitted and wide lift depths, both wall axes, ramp exclusion, terrain corners and no casters");
}
static void sign_terrain(int wide){
 auxiliary=wide;
 terrain(1,0); /* sloped ground is never a ledge */
 const int corners[][4]={{0,3,54,51},{0,1,55,54},{0,3,54,0}};
 for(unsigned i=0;i<3;i++){
  unsigned pt[4];
  for(unsigned j=0;j<4;j++){
   unsigned k=corners[i][j];
   fc_set_u8(H+12+k,i==1 && (j==0 || j==3)?0:20);
   pt[j]=B+8*k;
   fc_set_u16(pt[j]+4,8500+wide*100+k);
  }
  real_shadow_face(P+(i+1)*56,pt[0],pt[1],pt[2],pt[3]);
 }
 auxiliary=0;
}
static void sign_tags(void){
 for(int w=0;w<2;w++){
  sign_terrain(0);
  if(w)sign_terrain(1);
  lifts[w].count=1;
  lifts[w].face[0]=(struct fc_occlusion_face){(w?fc_wide_address(P):P)+4*56,
      {{9000,9100,9200,9300},-7680,OCC_SIGN}};
  const struct fc_occlusion_pass *p=real_occlusion_prepare(w);
  assert(p && !p->tags[0].role && p->tags[4].role==OCC_SIGN && p->tags[4].height==-7680);
  for(int i=1;i<=3;i++){
   assert(p->tags[i].role==OCC_LEDGE && p->tags[i].height==5120);
   assert(p->tags[i].depth[0]==8500+w*100);
  }
  assert(!p->tags[3].depth[3]);
  lifts[w].face[0].tag.role=OCC_DECK;
  p=real_occlusion_prepare(w);
  assert(p && !p->tags[1].role && !p->tags[2].role && !p->tags[3].role);
  assert(!fc_shadow_prepare(w,100) && !real_occlusion_prepare(w));
  lifts[w].count=0;
 }
 puts("PASS sign base and upper terrain, level tiles, diagonal walls, triangle, ramp and lift isolation");
}
static void deferred_flame(uint32_t owner,uint32_t node){
 fc_set_u8(owner+PC_FX_FLAGS,FC_FX_DEFER);
 real_light_sprite(node,2,3);
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 fc_set_u8(owner+PC_FX_FLAGS,0);
}
static void flame_tags(void){
 enum { camera=0x40000,owner=0x40100,def=0x40200,leaf=0x40300,next=0x40400,
        node=0x40500,tail=0x40600,orphan=0x40700 };
 fc_set_u32(PC_VIEW,camera);
 fc_set_u32(camera+124,123);
 fc_set_u32(pc_fx_bucket(FC_BUCKET_SPRITE),owner);
 fc_set_u32(owner+PC_FX_DEFINITION,def);
 fc_set_u32(owner+PC_FX_AUXILIARY,node);
 fc_set_u16(node+PC_SPRITE_KEY,-6);
 fc_set_u32(node+PC_SPRITE_FLAGS,0x4060605e);
 fc_set_u16(node+PC_SPRITE_X,-1);
 fc_set_u16(node+PC_SPRITE_Y,-24);
 fc_set_u16(node+PC_SPRITE_Z,32);
 fc_set_u16(node+PC_SPRITE_WIDTH,442);fc_set_u16(tail+PC_SPRITE_WIDTH,442);
 fc_set_u32(FC_DRAW_CURSOR,P+FC_DRAW_PACKET_BYTES);
 /* The two injury layers and their smoke neighbours share a chain.
    Give each the same visible billboard to isolate the owner test. */
 for(int id=190;id<=193;id++){
  fc_set_u8(def+PC_FX_DEF_ID,id);
  real_shadow_begin(3,4,T);
  real_light_sprite(node,2,3);
  const struct fc_light_pass *p=fc_lights_prepare();
  const struct fc_fire_pass *fire=fc_fire_prepare(0);
  if(id==190 || id==193){assert(!p && !fire);continue;}
  assert(fire && fire->count==1 && fire->sprites[0].packet==P && !fire->sprites[0].tip);
  assert(fire->sprites[0].radius==442*8 && fire->sprites[0].y==-384);
  assert(p && p->count==1 && p->eye.x==123);
  const struct fc_light_source *s=p->sources;
  assert(s->kind==FC_LIGHT_BURN && s->rgb[0]>s->rgb[1] && s->rgb[1]>s->rgb[2]);
  assert(s->center.x==2*131072-16 && s->center.y==-384 && s->center.z==3*131072+512);
 }
 fc_set_u8(def+PC_FX_DEF_ID,191);
 real_shadow_begin(3,4,T);
 fc_set_u8(owner+PC_FX_MODE,FC_FX_MODE_BANK);
 real_light_sprite(node,2,3);
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 fc_set_u8(owner+PC_FX_MODE,0);
 deferred_flame(owner,node);
 real_light_sprite(node,2,3);
 real_shadow_begin(3,4,T); /* another camera, even if the first never prepared */
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 fc_set_u32(pc_fx_bucket(FC_BUCKET_SPRITE),0);
 fc_set_u32(pc_fx_bucket(FC_BUCKET_RIBBON),owner);
 fc_set_u32(owner+PC_RIBBON_FIRST_LEAF,leaf);
 fc_set_u32(leaf+PC_LEAF_NEXT,next);
 fc_set_u32(leaf+PC_LEAF_SPRITE,node);
 fc_set_u32(next+PC_LEAF_SPRITE,tail);
 fc_set_u16(node+PC_SPRITE_KEY,-8);fc_set_u16(tail+PC_SPRITE_KEY,-8);
 fc_set_u32(node+PC_SPRITE_FLAGS,0x0080ff1e);fc_set_u32(tail+PC_SPRITE_FLAGS,0x0080ff1e);
 fc_set_u16(tail+PC_SPRITE_X,512);
 const struct {unsigned id,bank,released,local,count;} jets[]={
  {40,1,0,0,2},{40,1,1,0,2},{45,1,0,0,2},{45,1,1,0,2},
  {117,0,0,0,0},{117,0,1,0,2},{166,1,1,0,0},{40,1,0,1,0},
  {40,0,0,0,0},{45,0,1,0,0},{117,1,1,0,0}
 };
 for(unsigned i=0;i<sizeof jets/sizeof *jets;i++){
  real_shadow_begin(3,4,T);
  fc_set_u8(def+PC_FX_DEF_ID,jets[i].id);
  fc_set_u8(owner+PC_FX_MODE,jets[i].bank?FC_FX_MODE_BANK:0);
  fc_set_u16(owner+PC_FX_POLICY,jets[i].local?RIBBON_LOCAL_POLICY:0);
  fc_set_u16(owner+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES|(jets[i].released?FC_RIBBON_NO_EMISSION:0));
  real_light_sprite(node,2,3);
  real_light_sprite(tail,2,3);
  const struct fc_light_pass *p=fc_lights_prepare();
  const struct fc_fire_pass *fire=fc_fire_prepare(0);
  if(jets[i].count || (jets[i].id==117 && !jets[i].bank))assert(fire && fire->count==2);
  else assert(!fire);
  if(!jets[i].count){assert(!p);continue;}
  assert(p && p->count==jets[i].count && p->sources[0].kind==FC_LIGHT_FLAME);
  assert(p->sources[1].kind==FC_LIGHT_FLAME && p->sources[1].center.x==2*131072+8192);
 }
 /* Both admitted tip halves are needed, and only the attached leaf
    shares their contour. Repeated wide expansion keeps the stock key. */
 struct fc_light_position flame={123,-13089,456};
 for(unsigned parts=1;parts<=2;parts++){
  real_shadow_begin(3,4,T);
  fc_set_u8(def+PC_FX_DEF_ID,117);
  fc_set_u8(owner+PC_FX_MODE,0);
  fc_set_u16(owner+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES|FC_RIBBON_SPLIT);
  fc_set_u32(FC_DRAW_CURSOR,P+FC_DRAW_PACKET_BYTES);
  real_light_sprite(node,2,3);
  fc_set_u32(FC_DRAW_CURSOR,fc_get_u32(FC_DRAW_CURSOR)+FC_DRAW_PACKET_BYTES);
  real_light_sprite(tail,2,3);
  fc_set_u32(FC_DRAW_CURSOR,F+parts*FC_DRAW_PACKET_BYTES);
  real_light_trail(owner,flame,0x0080ff00,F);
  assert(fc_lights_prepare()->count==1);
  for(unsigned i=0;i<3;i++){
   unsigned offset=i<2?0x10000:0;
   const struct fc_fire_pass *fire=fc_fire_prepare(offset!=0);
   assert(fire && fire->count==2);
   assert(fire->sprites[0].packet==P+offset && fire->sprites[0].tip==(parts==2?F+offset:0));
   assert(fire->sprites[1].packet==P+offset+FC_DRAW_PACKET_BYTES && !fire->sprites[1].tip);
  }
 }
 /* Only a live world-space debris trail has an upward extent. The
    mesh ends at its first marked leaf, even if a higher one follows. */
 struct fc_light_position tip={123,-13089,456};
 const struct {unsigned id,bank,marked;int first,last,rise;} debris[]={
  {117,0,0,-200,-100,0},{117,0,1,300,2000,300},{117,0,0,300,2000,1024},
  {117,1,0,300,2000,0},{40,1,0,300,2000,0},{116,0,0,300,2000,0}
 };
 for(unsigned i=0;i<sizeof debris/sizeof *debris;i++){
  real_shadow_begin(3,4,T);
  fc_set_u8(def+PC_FX_DEF_ID,debris[i].id);
  fc_set_u8(owner+PC_FX_MODE,debris[i].bank?FC_FX_MODE_BANK:0);
  fc_set_u16(owner+PC_FX_POLICY,0);
  fc_set_u16(owner+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES);
  fc_set_u32(leaf+PC_LEAF_Y,tip.y+debris[i].first);
  fc_set_u32(next+PC_LEAF_Y,tip.y+debris[i].last);
  fc_set_u8(next+PC_LEAF_FLAGS,debris[i].marked?FC_LEAF_MARKED:0);
  real_light_trail(owner,tip,0x0080ff00,0);
  real_light_emit(FC_LIGHT_GLOW,tip,1024,0x00001000);
  const struct fc_light_pass *p=fc_lights_prepare();
  assert(p && p->count==1 && p->sources[0].kind==FC_LIGHT_TRAIL);
  const struct fc_light_source *s=p->sources;
  assert(s->center.x==tip.x && s->center.y==tip.y && s->center.z==tip.z);
  assert(s->rise==debris[i].rise && s->rgb[0]>s->rgb[1] && s->rgb[2]==0);
 }
 real_shadow_begin(3,4,T);
 fc_set_u16(owner+PC_FX_POLICY,RIBBON_LOCAL_POLICY);
 real_light_trail(owner,tip,0x0080ff00,0);
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 /* The bright trail takes precedence near the tip, leaving the tail. */
 real_shadow_begin(3,4,T);
 fc_set_u8(def+PC_FX_DEF_ID,40);
 fc_set_u8(owner+PC_FX_MODE,FC_FX_MODE_BANK);
 fc_set_u16(owner+PC_FX_POLICY,0);
 fc_set_u16(owner+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES);
 real_light_sprite(node,2,3);
 real_light_sprite(tail,2,3);
 real_light_emit(FC_LIGHT_TRAIL,(struct fc_light_position){2*131072-2048,0,3*131072},0,0x0080ff00);
 const struct fc_light_pass *p=fc_lights_prepare();
 assert(p && p->count==2 && p->sources[0].kind==FC_LIGHT_TRAIL);
 assert(p->sources[1].kind==FC_LIGHT_FLAME && p->sources[1].center.x==2*131072+8192);
 real_shadow_begin(3,4,T);
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 deferred_flame(owner,node);
 fc_set_u16(owner+PC_RIBBON_FLAGS,0); /* mesh only */
 real_light_sprite(node,2,3);
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 fc_set_u16(owner+PC_RIBBON_FLAGS,FC_RIBBON_SPRITES);
 fc_set_u32(node+PC_SPRITE_FLAGS,0x0000071e);
 real_light_sprite(node,2,3); /* faded, tail off camera */
 fc_set_u16(orphan+PC_SPRITE_KEY,-8);
 fc_set_u32(orphan+PC_SPRITE_FLAGS,0x0080ff1e);
 real_light_sprite(orphan,2,3); /* unrelated sprite */
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 fc_set_u16(tail+PC_SPRITE_KEY,8); /* static material */
 real_light_sprite(tail,2,3);
 assert(!fc_lights_prepare() && !fc_fire_prepare(0));
 fc_set_u32(pc_fx_bucket(FC_BUCKET_RIBBON),0);
 fc_set_u32(PC_VIEW,0);
 puts("PASS injury flame owners, smoke, live and released jets, debris, tip overlap and camera isolation");
}
static void cast(int height,int n,int support) {
 int x=4*131072+4096,z=3*131072+4096;
 fc_set_u32(M+0x2c,height);fc_set_u8(M+0x4a,0x20);
 uint32_t world[5][3]={
  {x-1536,0,z},{x,0,z+2048},{x+1536,0,z},{x,0,z-2048},{x,0,z}
 };
 for(int k=0;k<n;k++){
  fc_set_u32(0x511dc0,P+56*(k*8+32));
  real_shadow_cast(M,world,0,support,64);
 }
}
int main(void){
 for(unsigned i=0;i<sizeof records/65536;i++)
  fc_record_pages[i]=(FcRecordPage){records+65536*i,sizeof records-65536*i};
 fc_set_u32(0x511fb8,4);
 lift_tags();
 sign_tags();
 flame_tags();
 for(int w=0;w<2;w++){
  for(int i=0;i<7;i++){
   auxiliary=0;terrain(2,i==4);
   if(w){auxiliary=1;terrain(2,i==4);auxiliary=0;}
   cast(i==1?15000:4096,i==2?5:1,i==3);
   fc_set_u8(P+4,i==5?8:0);
   const struct fc_shadow_pass *p=fc_shadow_prepare(w,100);
   assert(fc_shadow_prepare(w,101)==NULL);
   if(i==3||i==4||i==5){assert(!p);continue;}
   assert(p&&p->count==(i==2?4:1));
   assert(p->base==P+(w?0x10000:0));
   for(unsigned j=0;j<6;j++){
    assert(p->packet[0][j].ids[0]==(i==1?0:1));
    assert(p->packet[1][j].ids[0]==(i==1?1:0));
   }
   for(unsigned j=32;j<32+p->count*8;j++)assert(p->packet[j][0].ids[0]==255);
   assert(!p->packet[32+p->count*8]);
   assert(p->transforms[0][4]<0 && p->transforms[0][7]>0);
  }
 }
 puts("PASS 14 synthetic bridge, ramp, capacity, malformed sample, dynamic support, translucent and epoch checks");
}
