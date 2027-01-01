/* Functions of our own inside the game's program: armlift puts a call of rt_hook_<name> before the instruction that tools/armlift/hooks.txt
   describes. A hook sees and changes the registers (c->r) and the memory (bus_rd8 ...) of the game. It returns 0 to let the game go on, or the
   address the game goes on at instead (c->r[14] at the entry of a function = the function is replaced). State belongs into the game's memory, not
   into variables here: snapshots keep only the former. GPL-3.0-or-later. */
#pragma once
#include "arm_rt.h"
uint32_t rt_hook_figure_colours(Cpu *c);    /* r0 fighter, r2 which palette of its sprite: 0, or 1 while powered up */
uint32_t rt_hook_skill_looks(Cpu *c);       /* r0 character, r1 skill from 0: effects and sounds of a skill */
uint32_t rt_hook_effect_starts(Cpu *c);     /* r0 number of the effect (0x8000000 + file << 12 + number), r1 where; gives the effect or 0 in r0 */
uint32_t rt_hook_skill_name(Cpu *c);        /* r8 skill from 1, r5 name of its table, r0 line of its name in btl_mes_BLAST */
uint32_t rt_hook_skill_help(Cpu *c);        /* in a fight: r4 skill from 1, r1 line of its explanation in btl_mes_BLAST */
uint32_t rt_hook_skill_title(Cpu *c);       /* r9 fighter, r4 skill from 0, r0 line of its name in btl_mes_BLAST: the title over a scene */
uint32_t rt_hook_revive_check(Cpu *c);      /* r4 how far the search for a fallen member got */
uint32_t rt_hook_weaken_sound(Cpu *c);      /* r5 the number to play, the right one is on the stack */
uint32_t rt_hook_piece_drawn(Cpu *c);       /* r11 animation, r3 tile of one of its pieces (long form) */
uint32_t rt_hook_skill_works(Cpu *c);       /* r11 fighter, [sp + 8] skill from 0: a skill does what its table line says */
uint32_t rt_hook_specials_listed(Cpu *c);   /* the list of skills in a fight; r4 fighter, [sp + 0x7C] its skills, [sp + 0x10] the last one + 1 */
uint32_t rt_hook_special_whose(Cpu *c);     /* r4 fighter, r0 his character: only Goku (1) can have an attack that is refused */
uint32_t rt_hook_figure_clothes(Cpu *c);    /* in a fight: r8 character from 0, r4 clothes, r3 number of the picture */
uint32_t rt_hook_player_clothes(Cpu *c);    /* on the map: r4 character from 0, r1 clothes - 1, r5 number of the picture */
uint32_t rt_hook_clothes_drawn(Cpu *c);     /* in the menu: r10 character from 0, r4 clothes */
uint32_t rt_hook_clothes_face(Cpu *c);      /* the small faces: r10 character from 0, r1 clothes - 1 */
uint32_t rt_hook_clothes_picture(Cpu *c);   /* the big picture in the status menu: r4 character from 1, r3 clothes */
uint32_t rt_hook_member_asked(Cpu *c);      /* Pty.CheckBtlMember2 of the scripts: r0 character; gives the answer in r0 */
uint32_t rt_hook_skill_help_whose(Cpu *c);  /* just before skill_help: r3 character */
uint32_t rt_hook_special_chosen(Cpu *c);    /* r4 fighter, r0 the special attack just chosen, from 0 */
/* Places in the game's program, for hooks that let the game run one of its functions: put them into r[14] or return them. */
extern const uint32_t rt_at_member_asked, rt_at_effect_starts, rt_at_effect_delete, rt_at_piece_next, rt_at_flag_asked;      /* effect_delete: r0 effect, 0 is allowed; piece_next: leaves a piece out; flag_asked: 28 bytes
   behind it stands where the flags of the story are */
