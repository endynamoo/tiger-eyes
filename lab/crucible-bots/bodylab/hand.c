/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The bots' hand on the stick, run by the game itself: the last thing before the players update takes the actions (hand.py puts it there).
 *
 * The brains decide 10 to 45 times a second where a bot looks, and the lock-on (godaim.py) puts the view on its target in one tick: on the screen both
 * are a jerk. Here every bot's view goes to where it was told to on a damped spring, once per tick: it starts softly, has a top speed, ends softly,
 * and follows what moves without lagging behind. The walk is written for the view as it is, so that it leads where it led.
 *
 * Build 56578. gcc -O2 -fPIC -mabi=sysv -ffreestanding -fno-stack-protector -mno-red-zone -fcf-protection=none -fno-asynchronous-unwind-tables -c hand.c
 * (no constants of its own: they would need a place, so pi comes with the page)
 */
typedef unsigned int u32;
typedef unsigned long long u64;

#define ACTIONS 0x26C7100u           /* the actions, one for each player (actions.py: UPDATE + 0x20) */
#define ACTION 0xE0u
enum { HANDS = 20, FIRST = 0x40 };

struct hand {                        /* 64 bytes */
    u32 on, player;
    u32 begin, begun;                /* they differ: the view begins at yaw0, pitch0 (a new body) */
    float yaw0, pitch0;
    float stiff, most, go;           /* 1/s; rad/s at most; rad/s2 to get going */
    float side;                      /* the sign of its strafe */
    float yaw, pitch;                /* the view as it is */
    float turning, nodding;          /* rad/s */
    float want, moves;               /* where it was told to look a tick ago; how fast that moves, rad/s */
};

struct page {
    u32 on, ticks;
    float dt, pi;
    float jump;                      /* rad/s: an order that moves faster than this is a new one, not something that moves */
    float back;                      /* rad: from here on nobody sprints */
    float far;                       /* rad: no order is as large as that */
    float soft;                      /* how much of a tick's motion counts */
};

static inline float wrap(float a, float pi)
{
    for (int k = 0; k < 8 && a > pi; k++) a -= pi + pi;
    for (int k = 0; k < 8 && a < 0.0f - pi; k++) a += pi + pi;
    return a;
}

static inline float within(float a, float most)
{
    return a > most ? most : a < 0.0f - most ? 0.0f - most : a;
}

static inline float bring(float left, float speed, float moves, const struct hand *h, float dt)
{
    float push = h->stiff * h->stiff * left - (h->stiff + h->stiff) * (speed - moves);
    if (push * speed >= 0.0f)        /* (it may brake as it likes) */
        push = within(push, h->go);
    return within(speed + push * dt, h->most);
}

__attribute__((used, section(".text.a"))) void hands(struct page *p, u64 base)
{
    if (!p->on)
        return;
    p->ticks++;
    for (u32 k = 0; k < HANDS; k++) {
        struct hand *h = (struct hand *)((char *)p + FIRST) + k;
        if (!h->on || h->player >= HANDS)
            continue;
        char *a = (char *)(base + ACTIONS + (u64)h->player * ACTION);
        float want = *(float *)(a + 8), nod = *(float *)(a + 0xC), pi = p->pi, dt = p->dt;
        if (!(want < p->far && want > 0.0f - p->far && nod < pi && nod > 0.0f - pi))
            continue;                /* no number: this tick is not ours */
        want = wrap(want, pi);
        if (h->begin != h->begun) {
            h->begun = h->begin, h->yaw = h->yaw0, h->pitch = h->pitch0, h->turning = h->nodding = h->moves = 0.0f, h->want = want;
        }
        float moved = wrap(want - h->want, pi) / dt;
        h->want = want;
        if (within(moved, p->jump) != moved)
            moved = 0.0f;
        h->moves += (moved - h->moves) * p->soft;
        h->turning = bring(wrap(want - h->yaw, pi) - h->moves * dt, h->turning, h->moves, h, dt);      /* (it is to be there after this tick) */
        h->yaw = wrap(h->yaw + h->turning * dt, pi);
        h->nodding = bring(nod - h->pitch, h->nodding, 0.0f, h, dt);
        h->pitch += h->nodding * dt;
        *(float *)(a + 8) = h->yaw;
        *(float *)(a + 0xC) = h->pitch;
        float off = wrap(want - h->yaw, pi), f = *(float *)(a + 0x20), s = *(float *)(a + 0x24) * h->side;
        double sn, cs;
        __asm__("fsincos" : "=t"(cs), "=u"(sn) : "0"((double)off));
        *(float *)(a + 0x20) = (float)cs * f - (float)sn * s;
        *(float *)(a + 0x24) = ((float)sn * f + (float)cs * s) * h->side;
        if (within(off, p->back) != off)
            *(u32 *)(a + 0x38) &= ~1u;
    }
}
