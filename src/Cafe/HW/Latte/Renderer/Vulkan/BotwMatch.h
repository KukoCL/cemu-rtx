/* Adapted from https://github.com/Revivedx/SavageWindRecomp/blob/main/runtime/nvn/vulkan/mvec_match.h
Git blob 3dc4e36ce701dc5a457e7d0c19ec0d2afb7224ef (matching primitives only)
MIT License

Copyright (c) 2026 Revivedx and the Savage Wind Recomp contributors
Copyright (c) 2026 Peiikai (LAS Recomp, on which this project is built)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

This license covers Savage Wind Recomp's own code and LAS Recomp's code it contains. It does not cover
The Legend of Zelda: Breath of the Wild or any other Nintendo property (including the code generated from a
user's copy of the game), nor the third-party components in third_party/, which keep their own licenses.
 */
// Per-object motion vectors (mvec.c): which of the previous frame's records is a draw's, by their fingerprints
// (tests/test_mvec_match.c)
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MVEC_CB 14    // the game's constant buffers, hardware slots 3..16
#define MVEC_INST 4   // instanced streams copied per draw
#define MVEC_FEAT 48  // a draw's fingerprint: the first 12 floats of each of its first 4 constant buffers

// One recorded draw: its identity, its match in the previous frame and its copied inputs (offsets in its frame's
// history buffer, mvec_records)
typedef struct {
    uint64_t key;
    uint64_t key2;  // the key without the index buffer and range (mvec.c prev_match_loose)
    uint32_t ord;   // among this frame's draws with the same key, in draw order
    int32_t prev;   // the matching record of the previous frame, -1: none
    float dist;     // its fingerprint's distance from that record's (fingerprint_distance)
    float jump;     // the largest change of a fingerprint value since that record (mvec_match.h; 0: none)
    uint8_t nfeat;
    bool huge;      // a value of it is over half the largest float (mvec_match.h mvec_huge)
    float feat[MVEC_FEAT];  // the fingerprint: what tells apart draws of one key (the object's own constants)
    uint8_t ncb, ninst;
    uint8_t cb_slot[MVEC_CB];
    uint32_t cb_off[MVEC_CB], cb_size[MVEC_CB];
    uint8_t inst_stream[MVEC_INST];
    uint32_t inst_off[MVEC_INST], inst_size[MVEC_INST];
    uint64_t hash;  // of its inputs: the constants its vertex shader reads (but the camera block's matrices) and instanced streams
} MvecRec;

// How far apart two fingerprints are: the mean relative difference of their values (0 equal, 1 unrelated); values
// that are no finite floats (integers, flags) count as equal or different by their bits
static inline float fingerprint_distance(const MvecRec *a, const MvecRec *b) {
    int n = a->nfeat < b->nfeat ? a->nfeat : b->nfeat;
    if (!n || a->nfeat != b->nfeat) return 1;
    if (!memcmp(a->feat, b->feat, (size_t)n * sizeof a->feat[0])) return 0;  // (a still object: most draws)
    float d = 0;
    for (int i = 0; i < n; i++) {
        float x = a->feat[i], y = b->feat[i];
        if (!isfinite(x) || !isfinite(y)) { d += memcmp(&x, &y, 4) ? 1.0f : 0.0f; continue; }
        float s = fabsf(x) + fabsf(y);
        d += s > 1e-6f ? fabsf(x - y) / s : 0.0f;
    }
    return d / (float)n;
}

// The largest change of a fingerprint value between two fingerprints of n values (finite values: the others count in
// fingerprint_distance), or a negative number as soon as one is over limit
static inline float mvec_fingerprint_jump(const float *a, const float *b, int n, float limit) {
    float j = 0;
    for (int i = 0; i < n; i++) {
        if (!isfinite(a[i]) || !isfinite(b[i])) continue;
        float c = fabsf(a[i] - b[i]);
        if (c > limit) return -1;
        if (c > j) j = c;
    }
    return j;
}

// The largest jump with which a record can be the draw's: twice as far as the object moved between the record and its
// own match (rec_jump: 0 when it stood still or had none), or limit (world units)
static inline float mvec_jump_limit(float rec_jump, float limit) { return fmaxf(limit, 2 * rec_jump); }

// A finite value so large that the sum of two of them can overflow: fingerprint_distance is then 0 or no number for
// values far apart (mvec_candidate)
static inline bool mvec_huge(const float *f, int n) {
    uint32_t any = 0;
    for (int i = 0; i < n; i++) {
        uint32_t u;
        memcpy(&u, &f[i], 4);
        any |= (u & 0x7fffffffu) - 0x7f000000u < 0x00800000u;
    }
    return any;
}

// Whether the previous frame's record q can be the draw r's, and nearer than bd (then *d: its fingerprint distance,
// *jump: how far its values moved, 0 when equal). An object moves about as far in a frame as in the one before, so at
// most twice its record's own jump, or limit (mvec.c: 1 world unit) when that record stood still or was new. The
// distance alone can't tell two objects of one mesh apart: it is relative, and two trees 70 m apart at x = 2000 differ
// by 0.001. Standing still, BOTW's trees came and went from the frame's draws on some frames of the jitter's 8-frame
// cycle (none with SAVAGEWIND_JITTER=0); each one that came back took the nearest record, another tree's, and that
// tree's draw the next one: dozens of trunks got a vector of tens of metres for one frame (#1785). Refused, the one
// that came back gets no match (the camera's motion: it stands still) and leaves the others theirs. A new record that
// is its key's only one (lone) is kept at any distance: nothing else can be the draw (an arrow just shot, far faster
// than 1 unit a frame).
// The jump is asked first: where objects of one mesh stand around, most candidates are refused, most of those by one of
// the first values, and a refusal does not end the search. With the distance's divisions first, the thread that records
// the draws waited ~4.6 ms a frame for the matching (Ryzen 5 5600X, 5600 draws; #1859). (The same choices as distance
// first, for a limit over 1e-6: only a huge value makes a distance of 0, or none, out of a jump that large.)
static inline bool mvec_candidate(const MvecRec *r, const MvecRec *q, float bd, bool lone, float limit, float *d, float *jump) {
    int n = r->nfeat < q->nfeat ? r->nfeat : q->nfeat;
    if (lone && q->prev < 0) limit = INFINITY;
    else limit = mvec_jump_limit(q->jump, limit);
    float j = -1;
    if (!r->huge && !q->huge) {
        j = mvec_fingerprint_jump(r->feat, q->feat, n, limit);
        if (j < 0) return false;
    }
    *d = fingerprint_distance(r, q);
    if (*d >= bd) return false;
    if (!(*d > 0)) { *jump = 0; return true; }
    if (j < 0 && (j = mvec_fingerprint_jump(r->feat, q->feat, n, limit)) < 0) return false;
    *jump = j;
    return true;
}
