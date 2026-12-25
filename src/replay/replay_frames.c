#include "replay_frames.h"
#include "rendering/opengl/local_lights.h"
#include <stdlib.h>
#include <string.h>

enum { CLASSIC_BYTES=480*1280 };

/* Each decoder slot advances its revision monotonically. The slot points
   weakly to the latest copy. Older revisions live only in their pictures. */
struct page {
    struct page **slot;
    size_t refs;
    uint64_t revision;
    unsigned rows,format;
    uint8_t indices[FC_PAGE_PIXELS];
    uint16_t palette[];
};
struct frame {
    struct frame *next;
    fc_replay_picture picture;
    size_t bytes;
    unsigned count;
    struct page *pages[];
};
struct fc_replay_frames {
    size_t limit,bytes;
    struct frame *first,*last;
    struct page *slots[2][HD_MAX_TEXTURES];
};

static size_t page_bytes(unsigned rows){
    return sizeof(struct page)+rows*256*sizeof(uint16_t);
}
static void release(fc_replay_frames *frames,struct page *page){
    if(--page->refs)return;
    if(*page->slot==page)*page->slot=NULL;
    frames->bytes-=page_bytes(page->rows);
    free(page);
}
static void evict(fc_replay_frames *frames){
    struct frame *old=frames->first;
    frames->first=old->next;
    if(!frames->first)frames->last=NULL;
    for(unsigned i=0;i<old->count;i++)release(frames,old->pages[i]);
    frames->bytes-=old->bytes;
    free(old);
}
fc_replay_frames *fc_replay_frames_create(size_t limit){
    if(limit<sizeof(fc_replay_frames))return NULL;
    fc_replay_frames *frames=calloc(1,sizeof *frames);
    if(frames){
        frames->limit=limit;
        frames->bytes=sizeof *frames;
    }
    return frames;
}
void fc_replay_frames_destroy(fc_replay_frames *frames){
    if(!frames)return;
    while(frames->first)evict(frames);
    free(frames);
}
size_t fc_replay_frames_bytes(const fc_replay_frames *frames){
    return frames?frames->bytes:0;
}

/* Size a complete picture before making room. The two camera limits match
   the decoder's 8192 packets of at most six vertices each. All arrays and
   page banks together fit in size_t even on a 32-bit host. */
struct page_request {
    struct page **slot,*hit;
    const hd_texture *source;
};
struct plan {
    struct page_request pages[2*HD_MAX_TEXTURES];
    unsigned count;
    size_t shared,fresh;
};
static int plan_view(struct plan *plan,struct page **slots,const hd_camera *v){
    if(!v->draws || !v->draw_count || v->draw_count>8192 ||
       !v->vertices || !v->vertex_count || v->vertex_count>8192*6 ||
       v->texture_count>HD_MAX_TEXTURES || (v->texture_count && !v->textures) ||
       v->caster_count>FC_SHADOW_MAX || (v->caster_count && !v->casters) ||
       v->lamp_count>FC_LIGHT_LIMIT || (v->lamp_count && !v->lamps))return 0;
    for(unsigned i=0;i<v->draw_count;i++){
        const hd_draw *d=v->draws+i;
        if((v->order && v->order[i]>=v->draw_count) ||
           d->first>v->vertex_count || d->count>v->vertex_count-d->first ||
           (d->shade!=HD_SOLID && d->tex>=v->texture_count))return 0;
    }
    uint8_t used[HD_MAX_TEXTURES]={0};
    for(unsigned i=0;i<v->texture_count;i++){
        const hd_texture *t=v->textures+i;
        if(t->slot>=HD_MAX_TEXTURES || used[t->slot] || !t->indices || !t->palette ||
           !t->revision || (t->rows!=1 && t->rows!=64) ||
           (t->format!=HD_PACKED_4BIT && t->format!=HD_INDEXED_8BIT))return 0;
        used[t->slot]=1;
        struct page *page=slots[t->slot];
        if(page && (page->revision>t->revision || page->rows!=t->rows || page->format!=t->format))
            return 0;
        if(page && page->revision==t->revision)plan->shared+=page_bytes(t->rows);
        else{
            page=NULL;
            plan->fresh+=page_bytes(t->rows);
        }
        plan->pages[plan->count++]=(struct page_request){slots+t->slot,page,t};
    }
    return 1;
}
static int plan_picture(fc_replay_frames *frames,struct plan *plan,const fc_replay_picture *p){
    const hd_camera *main=p->main,*left=p->left;
    if(p->classic)return !main && !left;
    if(!main || main->presentation.view!=(left?HD_VIEW_RIGHT:HD_VIEW_SINGLE))return 0;
    if(!plan_view(plan,frames->slots[0],main))return 0;
    return !left || (left->presentation.view==HD_VIEW_LEFT && left->serial==main->serial &&
           left->presentation.width==main->presentation.width &&
           left->presentation.height==main->presentation.height &&
           left->source_width==main->source_width && left->source_height==main->source_height &&
           plan_view(plan,frames->slots[1],left));
}
static struct page *copy_page(fc_replay_frames *frames,const struct page_request *request){
    const hd_texture *t=request->source;
    size_t n=page_bytes(t->rows);
    struct page *page=malloc(n);
    if(!page)return NULL;
    page->slot=request->slot;
    page->refs=1;
    page->revision=t->revision;
    page->rows=t->rows;
    page->format=t->format;
    memcpy(page->indices,t->indices,sizeof page->indices);
    memcpy(page->palette,t->palette,t->rows*256*sizeof *page->palette);
    frames->bytes+=n;
    return page;
}

/* Pack all moving arrays into the frame allocation. A null destination
   measures the exact same layout, including alignment between arrays. */
struct storage { unsigned char *base; size_t bytes; };
static void *append(struct storage *s,const void *data,size_t bytes){
    if(!bytes)return NULL;
    const size_t a=_Alignof(max_align_t);
    size_t start=(s->bytes+a-1)/a*a;
    s->bytes=start+bytes;
    return s->base?memcpy(s->base+start,data,bytes):NULL;
}
static const hd_camera *copy_view(struct storage *s,const hd_camera *v,const struct page_request *pages){
    hd_camera copy=*v;
    copy.vertices=append(s,v->vertices,v->vertex_count*sizeof *v->vertices);
    copy.draws=append(s,v->draws,v->draw_count*sizeof *v->draws);
    copy.order=append(s,v->order,v->order?v->draw_count*sizeof *v->order:0);
    copy.casters=append(s,v->casters,v->caster_count*sizeof *v->casters);
    copy.lamps=append(s,v->lamps,v->lamp_count*sizeof *v->lamps);
    /* Each mask addresses this picture's lamps. The decoder recycles
       its wall list as soon as the next camera is submitted. */
    copy.walls=append(s,v->walls,v->walls?sizeof *v->walls:0);
    hd_texture *textures=append(s,v->textures,v->texture_count*sizeof *textures);
    if(textures)for(unsigned i=0;i<v->texture_count;i++){
        textures[i].indices=pages[i].hit->indices;
        textures[i].palette=pages[i].hit->palette;
        textures[i].original=NULL;
    }
    copy.textures=textures;
    return append(s,&copy,sizeof copy);
}
static size_t snapshot(struct frame *out,const fc_replay_picture *p,const struct plan *plan){
    struct storage s={(unsigned char *)out,sizeof *out+plan->count*sizeof *out->pages};
    fc_replay_picture copy=*p;
    if(p->classic)copy.classic=append(&s,p->classic,CLASSIC_BYTES);
    else{
        copy.main=copy_view(&s,p->main,plan->pages);
        if(p->left)copy.left=copy_view(&s,p->left,plan->pages+p->main->texture_count);
    }
    if(out)out->picture=copy;
    return s.bytes;
}
int fc_replay_frames_push(fc_replay_frames *frames,const fc_replay_picture *picture){
    if(!frames || !picture || !picture->tick)return 0;
    if(frames->last){
        const fc_replay_picture *last=&frames->last->picture;
        if(picture->tick==last->tick)return picture->elapsed==last->elapsed;
        if(picture->tick<last->tick || picture->elapsed<last->elapsed)return 0;
    }
    struct plan plan={0};
    if(!plan_picture(frames,&plan,picture))return 0;
    size_t bytes=snapshot(NULL,picture,&plan);
    if(bytes+plan.fresh+plan.shared>frames->limit-sizeof *frames)return 0;

    /* Hold hits through eviction even if only one picture fits. A picture
       older than ten seconds could put the next rewind outside the clock
       index when there was a gap at the edge of the cache. */
    for(unsigned i=0;i<plan.count;i++)if(plan.pages[i].hit)plan.pages[i].hit->refs++;
    while(frames->first && (bytes+plan.fresh>frames->limit-frames->bytes ||
          picture->elapsed-frames->first->picture.elapsed>FC_REPLAY_RECENT_UNITS))
        evict(frames);
    struct frame *frame=malloc(bytes);
    if(!frame)goto fail;
    for(unsigned i=0;i<plan.count;i++){
        struct page_request *r=plan.pages+i;
        if(!r->hit)r->hit=copy_page(frames,r);
        if(!r->hit)goto fail;
        frame->pages[i]=r->hit;
    }
    snapshot(frame,picture,&plan);
    frame->count=plan.count;
    frame->bytes=bytes;
    frame->next=NULL;
    for(unsigned i=0;i<plan.count;i++)*plan.pages[i].slot=frame->pages[i];
    frames->bytes+=bytes;
    if(frames->last)frames->last->next=frame;
    else frames->first=frame;
    frames->last=frame;
    return 1;
fail:
    free(frame);
    for(unsigned i=0;i<plan.count;i++)if(plan.pages[i].hit)release(frames,plan.pages[i].hit);
    return 0;
}

static const struct frame *lookup(const fc_replay_frames *frames,unsigned tick){
    if(!frames)return NULL;
    for(const struct frame *f=frames->first;f && f->picture.tick<=tick;f=f->next)
        if(f->picture.tick==tick)return f;
    return NULL;
}
const fc_replay_picture *fc_replay_frames_find(const fc_replay_frames *frames,unsigned tick){
    const struct frame *f=lookup(frames,tick);
    return f?&f->picture:NULL;
}
const fc_replay_picture *fc_replay_frames_next(const fc_replay_frames *frames,unsigned tick){
    const struct frame *f=lookup(frames,tick);
    return f && f->next?&f->next->picture:NULL;
}
