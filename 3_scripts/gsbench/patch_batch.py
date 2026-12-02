import sys
p = sys.argv[1]
s = open(p, encoding="utf-8").read()
def rep(a, b):
    global s
    assert a in s, a[:60]
    s = s.replace(a, b, 1)

rep("#define GE_VFMT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)\n", "")
rep("typedef struct { float u, v; uint32_t c; float x, y, z; } GeVtx;\n",
    "typedef struct { float u, v; uint32_t c; float x, y, z; } GeVtx;\n"
    "#define GE_VFMT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)\n")
rep("static void ge_begin(void)\n{", '''/* triangle batch: consecutive triangles with the same GS state go to the GE as one GU_TRIANGLES draw (each draw
   with its own state setup cost ~29 us, ~2000 a frame in the field). Flushed before any other GE command. */
#define GE_BAT_MAX 480                                  /* vertices: 11.5 KB, within the list margin of ge_setup */
static GeVtx ge_bat[GE_BAT_MAX];
static int ge_bat_n, ge_bat_valid;
static uint64_t ge_bat_key[12];
static float ge_bat_usc, ge_bat_vsc;
static uint32_t ge_bat_draws, ge_bat_tris, ge_bat_setups;
static void ge_bat_flush(void)
{
    if (!ge_bat_n) return;
    GeVtx *v = (GeVtx *)sceGuGetMemory((uint32_t)ge_bat_n * sizeof(GeVtx));
    memcpy(v, ge_bat, (uint32_t)ge_bat_n * sizeof(GeVtx));
    sceGuDrawArray(GU_TRIANGLES, GE_VFMT, ge_bat_n, 0, v);
    ge_bat_draws++;
    ge_bat_n = 0;
}

static void ge_begin(void)
{''')
rep("    if (!ge_open) return;\n    uint32_t t_s = GS_NOW();\n    sceGuFinish();",
    "    if (!ge_open) return;\n    ge_bat_flush();\n    ge_bat_valid = 0;\n    uint32_t t_s = GS_NOW();\n    sceGuFinish();")
rep("static int ge_setup(const GsCtx *k, int tex, float *usc, float *vsc)\n{\n",
    "static int ge_setup(const GsCtx *k, int tex, float *usc, float *vsc)\n{\n    ge_bat_flush();\n    ge_bat_valid = 0;\n")
rep("static int ge_triangle(const Vtx *a, const Vtx *b, const Vtx *c)\n{", '''/* the triangle clipped to the surface (see ge_triangle): the polygon in p (up to 7 vertices), its vertex count */
static int ge_clip(const GeVtx *t3, GeVtx *p, int gouraud)
{
    p[0] = t3[0]; p[1] = t3[1]; p[2] = t3[2];
    if (ge_inside(&t3[0]) && ge_inside(&t3[1]) && ge_inside(&t3[2])) return 3;
    GeVtx q[8];
    int n = 3;
    for (int axis = 0; axis < 4 && n >= 3; axis++) {
        int m = 0;
        for (int i = 0; i < n; i++) {
            const GeVtx *s = &p[i], *e = &p[(i + 1) % n];
            float ds = ge_edge(s, axis), de = ge_edge(e, axis);
            if (ds >= 0.0f) q[m++] = *s;
            if ((ds >= 0.0f) != (de >= 0.0f)) {
                float f = ds / (ds - de);
                GeVtx r;
                r.x = s->x + (e->x - s->x) * f; r.y = s->y + (e->y - s->y) * f; r.z = s->z + (e->z - s->z) * f;
                r.u = s->u + (e->u - s->u) * f; r.v = s->v + (e->v - s->v) * f;
                uint32_t cc = 0;
                for (int sh = 0; sh < 32; sh += 8) {
                    float cs = (float)((s->c >> sh) & 0xFF), ce = (float)((e->c >> sh) & 0xFF);
                    cc |= (uint32_t)(cs + (ce - cs) * f + 0.5f) << sh;
                }
                r.c = gouraud ? cc : t3[2].c;
                if (axis == 0) r.x = 0.0f; else if (axis == 1) r.y = 0.0f; else if (axis == 2) r.x = GE_CLIP_W; else r.y = GE_CLIP_H;
                q[m++] = r;
            }
        }
        n = m;
        for (int i = 0; i < n; i++) p[i] = q[i];
    }
    return n;
}
static int ge_triangle(const Vtx *a, const Vtx *b, const Vtx *c)
{''')
rep("    if (!ge_setup(k, tex, &usc, &vsc)) return 0;\nset:\n    sceGuShadeModel(gouraud ? GU_SMOOTH : GU_FLAT);\n", '''    {
        uint64_t key[12] = {k->frame, k->zbuf, k->tex0, k->tex1, k->clamp, k->alpha, k->test, k->scissor, texa,
                            (prim & 0x7F8) | (uint64_t)tex << 32 | (uint64_t)(k == &ctx[1]) << 33, gs_gen,
                            (uint64_t)ge_zclear_pending};
        if (ge_bat_valid && ge_open && !memcmp(key, ge_bat_key, sizeof key)) {
            usc = ge_bat_usc; vsc = ge_bat_vsc;
            goto batch;
        }
        if (!ge_setup(k, tex, &usc, &vsc)) return 0;
        ge_bat_setups++;
        sceGuShadeModel(gouraud ? GU_SMOOTH : GU_FLAT);
        memcpy(ge_bat_key, key, sizeof key);
        ge_bat_key[10] = gs_gen; ge_bat_key[11] = (uint64_t)ge_zclear_pending;
        ge_bat_usc = usc; ge_bat_vsc = vsc;
        ge_bat_valid = 1;
    }
batch:
    {
        GeVtx t3[3];
        ge_vertex(&t3[0], k, a, gouraud ? a->c : c->c, tex, usc, vsc);
        ge_vertex(&t3[1], k, b, gouraud ? b->c : c->c, tex, usc, vsc);
        ge_vertex(&t3[2], k, c, c->c, tex, usc, vsc);
        GeVtx p[8];
        int n = ge_clip(t3, p, gouraud);
        if (n < 3) { ge_draws++; return 1; }
        if (ge_bat_n + (n - 2) * 3 > GE_BAT_MAX) {
            ge_bat_flush();
            if (sceGuCheckList() > GE_LIST_BYTES - 16384) ge_bat_valid = 0;   /* list nearly full: full setup next */
        }
        for (int i = 1; i + 1 < n; i++) {
            ge_bat[ge_bat_n++] = p[0]; ge_bat[ge_bat_n++] = p[i]; ge_bat[ge_bat_n++] = p[i + 1];
        }
        if (n > 3) ge_clipped++;
        ge_bat_tris++;
        ge_draws++;
        if (!ge_bat_valid) ge_bat_flush();
        return 1;
    }
set:
    sceGuShadeModel(gouraud ? GU_SMOOTH : GU_FLAT);
''')
rep("    ge_end();\n    ge_frame++;\n", '''    ge_end();
    ge_frame++;
    if (ge_frame % 120 == 0) {                         /* DIAG: batching */
        static uint32_t pt, ps, pd;
        LOG("GEBATCH: frame %u: %u triangles, %u setups, %u batch draws (last 120 frames)\\n", ge_frame, ge_bat_tris - pt,
            ge_bat_setups - ps, ge_bat_draws - pd);
        pt = ge_bat_tris; ps = ge_bat_setups; pd = ge_bat_draws;
    }
''')
open(p, "w", encoding="utf-8").write(s)
print("ok")
