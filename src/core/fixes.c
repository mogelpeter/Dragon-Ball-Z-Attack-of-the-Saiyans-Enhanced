/* Mistakes of the original game put right, as functions of our own at the places named in tools/armlift/hooks.txt. GPL-3.0-or-later. */
#include "machine.h"
#include "hooks.h"

/* An item that brings back everybody who has fallen, used in the menu: the game goes through the six members up to the first who has fallen, but then
   compares with 3, the number of places in a fight, and not with 6. So it was refused when the fourth one is the first who has fallen, and used up for
   nothing when nobody has. None of the game's own items is of this kind (its two feathers are for one member): this is for mods. */
uint32_t rt_hook_revive_check(Cpu *c) { c->r[4] = c->r[4] == 6 ? 3 : 0; return 0; }

/* The cards that weaken an enemy (Blunder, Bravado, Defocus, Inattention Card) played the number of their picture effect as a sound. The sound's own
   number stands right behind it. */
uint32_t rt_hook_weaken_sound(Cpu *c) { c->r[5] = RD32(c->r[13] + 0x94); return 0; }
