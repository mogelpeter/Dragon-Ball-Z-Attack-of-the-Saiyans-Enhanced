/* Mods that come with the game (front.c puts them into the mods folder once, turned off). Also examples: docs/MODS.md. They hold no data of the
   game: the tables only say by how much a number changes. */
#pragma once
typedef struct { const char *folder, *path, *text; } BuiltinFile;      /* the files of a mod stand together */
static const BuiltinFile builtin_mods[] = {
    { "debug-room", "mod.ini",
      "name = Developer room\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = Hold SELECT while Kame House loads to enter the developers' test room: jump to maps and events, start fights, set items, party and clothes.\n"
      "description = It can change the story progress: play in a copy of your save.\n" },
    { "debug-room", "scripts/debug-room.txt",
      "# Pad.Press() gives the buttons held now; 4 is SELECT.\n"
      "[script/*/cf0/kam/kam01_00.sb]\n"
      "before main:\n"
      "    if Pad.Press() & 4:\n"
      "        System.FadeOut(0)\n"
      "        Cf.MapJump(\"dbg01_00\", 0, 193, 179, 0)      # map, 0, place, direction\n"
      "        wait 100\n"
      "        stop &main\n" },
    { "quick-training", "mod.ini",
      "name = Quick training\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = Less grinding: skills cost half the AP, every fight gives twice the EXP and AP.\n" },
    { "quick-training", "tables/enemy_param.tsv",
      "row\texp\tap\n"
      "*\t*2\t*2\n" },
    { "quick-training", "tables/boss_param.tsv",
      "row\texp\tap\n"
      "*\t*2\t*2\n" },
    { "quick-training", "tables/skill_goku.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/skill_gohan.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/skill_kuririn.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/skill_pikkoro.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/skill_tenshin.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/skill_yamcha.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/passive_goku.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/passive_gohan.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/passive_kuririn.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/passive_pikkoro.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/passive_tenshin.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "quick-training", "tables/passive_yamcha.tsv",
      "row\tuse_ap1\tuse_ap2\tuse_ap3\tuse_ap4\tuse_ap5\n"
      "*\t*0.5\t*0.5\t*0.5\t*0.5\t*0.5\n" },
    { "hard-mode", "mod.ini",
      "name = Hard mode\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = Enemies have half as much HP again and hit a quarter harder, bosses are also faster.\n" },
    { "hard-mode", "tables/enemy_param.tsv",
      "row\thp\tstr\ttec\n"
      "*\t*1.5\t*1.25\t*1.1\n" },
    { "hard-mode", "tables/boss_param.tsv",
      "row\thp\tstr\ttec\tagi\n"
      "*\t*1.5\t*1.25\t*1.1\t*1.15\n" },
};
