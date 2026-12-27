/* Mods that come with the game (front.c puts them into the mods folder once, turned off). Also examples: docs/MODS.md. They hold no data of the
   game: tables, scripts, colours and drawings of our own. */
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
    { "majin-buu", "mod.ini",
      "name = Majin Buu\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = A new boss for after the story: Majin Buu. Talk to the turtle at Kame House.\n"
      "description = He is made of a sprite in your own copy of the game, new colours and a drawing of our own.\n" },
    { "majin-buu", "scripts/buu.txt",
      "# The turtle at Kame House asks first; \"no\" goes on with what it always says. Enemy 218 = 174 + line 44 of boss_param.\n"
      "[script/*/cf0/kam/kam01_00.sb]\n"
      "before KameTalk:\n"
      "    if System.GetMaxFlag(0, 1199) >= 20:\n"
      "        TalkStart(1, 1, 0)\n"
      "        Talk.Msg(0, \"\", \"<p>A strange pink fellow was here. He ate all our sweets, and he wants to fight!<k><p>He is terribly strong, so save first. Do you want to face him?<k>\")\n"
      "        if Talk.YesNo(-1) == 0:\n"
      "            Talk.Close()\n"
      "            btl.SetEnemyPartyInit()\n"
      "            btl.SetEnemyParty(0, 0, 218, 0, 0, 0, 218, -1, -1, -1, -1, -1, 43, 16777217, none)\n"
      "            Cf.Encount(38, 0)\n"
      "            while btl.IsBattle() == 1:\n"
      "                wait 1\n"
      "            Sound.BGM(3)\n"
      "            TalkEnd(1, 1)\n"
      "            stop &KameTalk\n"
      "        Talk.Close()\n"
      "        TalkEnd(1, 1)\n" },
    { "majin-buu", "sprites/buu.txt",
      "# A new sprite: a copy of one of the game's with other colours and an antenna on its head.\n"
      "[btl/ene/ene221_03.chr = btl/ene/ene221_02.chr]\n"
      "colour 2 = 5A2873\n"
      "colour 3 = 8A46A8\n"
      "colour 4 = B04878\n"
      "colour 7 = FFE0F0\n"
      "colour 8 = D8609A\n"
      "colour 9 = F48CBC\n"
      "colour 10 = FFB4D6\n"
      "picture antenna\n"
      "    .....111111.....\n"
      "    ....1AA99981....\n"
      "    ...1AA9889981...\n"
      "    ..1AA981118981..\n"
      "    ..1A981...1981..\n"
      "    ..1A981...1981..\n"
      "    .1AA981...1981..\n"
      "    .1A9981....1981.\n"
      "    .1A9881....1881.\n"
      "    .1A9981.....11..\n"
      "    .1A9981.........\n"
      "    ..A998..........\n"
      "# mark 1 is the place above the head the game knows in every frame\n"
      "put antenna at -4 0 mark 1\n"
      "put antenna at -5 3 mark 1 animation 1\n"
      "put antenna at -5 2 mark 1 animation 2\n"
      "put antenna at -4 3 mark 1 animation 4\n"
      "put antenna at -4 1 mark 1 animation 4 frame 0\n"
      "put antenna at -4 1 mark 1 animation 4 frame 1\n"
      "put antenna at -4 3 mark 1 animation 5\n"
      "put antenna at -5 1 mark 1 animation 5 frame 3\n"
      "put antenna at -5 1 mark 1 animation 5 frame 4\n"
      "put antenna at -4 1 mark 1 animation 6\n"
      "put antenna at -8 1 mark 1 animation 8 frame 1\n" },
    { "majin-buu", "tables/boss_moves.tsv",
      "row\tlike\n"
      "44\t38\n" },
    { "majin-buu", "tables/boss_param.tsv",
      "row\tname_id\tfile\tpalno\tsize\tshadow\tpower\tzeni\texp\tap\tatk1\tatk2\tatk3\tatk4\tatk5\tatk6\tangry\tlv\thp\tmp\tstr\tdef\trec\ttec\tagi\tluc\tsleep\tbind\tpoison\tdark\tstan\tpanic\tfreez\tdead\tcarrot\tscript\tlist\n"
      "44\t227\tene221_03\t0\t1\t2\t1100000\t5000\t30000\t4000\t10\t10\t10\t25\t25\t20\t40\t75\t50000\t900\t190\t200\t90\t190\t120\t110\t100\t100\t100\t100\t100\t100\t100\t100\t100\tnappa\t0\n" },
    { "majin-buu", "tables/character_name.tsv",
      "row\ttext\n"
      "226\tMajin Buu\n" },
    { "dream-fights", "mod.ini",
      "name = Dream fights\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = The turtle at Kame House knows how to meet strong enemies again, as often as you like: Broly, two Saiyans at once, the Great Ape,\n"
      "description = Pilaf's gang, and a machine that is in the game's files but was never used.\n" },
    { "dream-fights", "scripts/dream-fights.txt",
      "# A fight: enemies are numbered as in enemy_param (line + 1) and boss_param (line + 174).\n"
      "[script/*/cf0/kam/kam01_00.sb]\n"
      "var pick\n"
      "function DreamFight:                                # up to three enemies (0 = none), how they stand, the music\n"
      "    Talk.Close()\n"
      "    btl.SetEnemyPartyInit()\n"
      "    btl.SetEnemyParty(0, arg3, arg0, arg1, arg2, 0, arg0, -1, -1, -1, -1, -1, arg4, 16777217, none)\n"
      "    if arg2 > 0:\n"
      "        btl.SetEnemyParty(0, arg3, arg0, arg1, arg2, 0, arg0, arg1, arg2, -1, -1, -1, arg4, 16777217, none)\n"
      "    elif arg1 > 0:\n"
      "        btl.SetEnemyParty(0, arg3, arg0, arg1, 0, 0, arg0, arg1, -1, -1, -1, -1, arg4, 16777217, none)\n"
      "    Cf.Encount(38, 0)\n"
      "    while btl.IsBattle() == 1:\n"
      "        wait 1\n"
      "    Sound.BGM(3)\n"
      "    return\n"
      "before KameTalk:\n"
      "    if System.GetMaxFlag(0, 1199) >= 20:\n"
      "        TalkStart(1, 1, 0)\n"
      "        Talk.Msg(0, \"\", \"<p>Close your eyes and dream of a strong enemy. Better save first!<k><p>Do you want to try?<k>\")\n"
      "        if Talk.YesNo(-1) == 0:\n"
      "            pick = Talk.Select(\"Who do you dream of?\", \"Broly\", \"Raditz and Nappa\", \"Nappa and Vegeta\", \"Great Ape Vegeta\", \"Others\")\n"
      "            switch pick:\n"
      "                case 0:\n"
      "                    DreamFight(216, 0, 0, 0, 43)\n"
      "                    break\n"
      "                case 1:\n"
      "                    DreamFight(187, 211, 0, 1, 43)\n"
      "                    break\n"
      "                case 2:\n"
      "                    DreamFight(212, 213, 0, 1, 44)\n"
      "                    break\n"
      "                case 3:\n"
      "                    DreamFight(214, 0, 0, 0, 44)\n"
      "                    break\n"
      "                case 4:\n"
      "                    pick = Talk.Select(\"Who do you dream of?\", \"Shu, Mai and Pilaf\", \"Forgotten Machine\", \"Nobody\")\n"
      "                    if pick == 0:\n"
      "                        DreamFight(182, 183, 217, 4, 41)\n"
      "                    elif pick == 1:\n"
      "                        DreamFight(219, 0, 0, 0, 43)\n"
      "                    break\n"
      "            Talk.Close()\n"
      "            TalkEnd(1, 1)\n"
      "            stop &KameTalk\n"
      "        Talk.Close()\n"
      "        TalkEnd(1, 1)\n" },
    { "dream-fights", "sprites/machine.txt",
      "# The machine was never finished: its frames lack the marks that start an attack (5) and its parts (10 to 13), so it could not hurt anybody.\n"
      "[btl/ene/ene200_01.chr]\n"
      "mark 5 at -40 -40 animation 3 frame 0\n"
      "mark 10 at -59 -27 animation 3 frame 1\n"
      "mark 11 at -90 -27 animation 3 frame 3\n"
      "mark 12 at -140 -27 animation 3 frame 5\n"
      "mark 12 at -140 -27 animation 3 frame 7\n"
      "mark 12 at -140 -27 animation 3 frame 9\n"
      "mark 15 at -140 0 animation 3\n"
      "mark 5 at -40 -40 animation 4 frame 0\n"
      "mark 10 at 0 -20 animation 4 frame 1\n"
      "mark 11 at -40 -45 animation 4 frame 4\n"
      "mark 13 at -110 0 animation 4 frame 7\n"
      "mark 13 at -110 0 animation 4 frame 9\n"
      "mark 15 at -110 0 animation 4\n" },
    { "dream-fights", "tables/boss_moves.tsv",
      "row\tlike\n"
      "45\t34\n" },
    { "dream-fights", "tables/boss_param.tsv",
      "row\tname_id\tfile\tpalno\tsize\tshadow\tpower\tzeni\texp\tap\tatk1\tatk2\tatk3\tatk4\tatk5\tatk6\tangry\tlv\thp\tmp\tstr\tdef\trec\ttec\tagi\tluc\tsleep\tbind\tpoison\tdark\tstan\tpanic\tfreez\tdead\tcarrot\tscript\tlist\n"
      "45\t228\tene200_01\t0\t2\t3\t250000\t5000\t12000\t2000\t60\t40\t0\t0\t0\t0\t40\t60\t26000\t600\t170\t170\t100\t170\t90\t80\t100\t100\t100\t100\t100\t100\t100\t100\t100\t-\t0\n" },
    { "dream-fights", "tables/character_name.tsv",
      "row\ttext\n"
      "227\tForgotten Machine\n" },
    { "story-mode", "mod.ini",
      "name = Story mode\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = For those who want to see the story: enemies and bosses have a third less HP and hit a quarter weaker.\n" },
    { "story-mode", "tables/boss_param.tsv",
      "row\thp\tstr\ttec\n"
      "*\t*0.67\t*0.75\t*0.75\n" },
    { "story-mode", "tables/enemy_param.tsv",
      "row\thp\tstr\ttec\n"
      "*\t*0.67\t*0.75\t*0.75\n" },
    { "generous-bosses", "mod.ini",
      "name = Generous bosses\n"
      "version = 1.0\n"
      "author = mogelpeter\n"
      "description = A won boss fight pays off: half as much EXP again, three times the AP and three times the Zeni.\n" },
    { "generous-bosses", "tables/boss_param.tsv",
      "row\tzeni\texp\tap\n"
      "*\t*3\t*1.5\t*3\n" },
};
