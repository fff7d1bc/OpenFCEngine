/* Optional entry diagnostics. No gameplay, device handling, scene capture
   or replay state depends on this callback. Private diagnostic builds can
   keep the entry count without imposing a call on every player routine. */
#ifdef FC_DESKTOP_PLAYER
static void inspect_radial(void) {
    /* Agent capture only. Keep the effect's cap, projected center,
       depth, radius and color for comparison with the native edition. */
    if(reader.file && !fc_watching() && A32(3)>=16 && A32(0))
        fprintf(stderr,"radial tick=%u cap=%u x=%d y=%d depth=%d radius=%d color=%08x bias=%u\n",
                tape_tick,A32(3),(int16_t)MEM16(A32(0)),(int16_t)MEM16(A32(0)+2),
                (int16_t)MEM16(A32(0)+4),(int)A32(4),A32(1),A32(5));
}

#endif

static void inspect_marker(void) {
    if(run && A32(0)==6) marker(A32(1));
}

void recomp_trace_enter(uint32_t va) {
#ifdef FC_DESKTOP_PLAYER
    if(fc_wide_running()){
        return;
    }
#endif
    nentry++;
    switch(va){
#ifdef FC_DESKTOP_PLAYER
    case 0x004271c0: inspect_radial(); break;
#endif
    case 0x00464020: case 0x0047a00c:
        fprintf(stderr,"translation-review address=%08x visit=%u tick=%u\n",va,visit.id,updates);
        break;
    case 0x0043fe30: rng_calls++; break;
    case 0x00424e60:
        if(run && A32(0)==6 && updates%4==1 && MEM8(A32(1)+PC_ACTOR_CLASS)==5) actor("unit",A32(1));
        break;
    case 0x00430e70: inspect_marker(); break;
    }
}
