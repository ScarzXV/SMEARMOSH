// Lyric fonts and the pronunciation dictionary, linked into the program as raw files.
#include "embed_lyrics.h"
#if defined(__APPLE__)
#define SEC ".const_data\n"
#define U "_"
#elif defined(_WIN32)
#define SEC ".section .rdata,\"dr\"\n"
#define U ""
#else
#define SEC ".section .rodata\n"
#define U ""
#endif
#define EMBED(sym, file) \
    __asm__(SEC ".balign 16\n.globl " U #sym "\n" U #sym ":\n.incbin \"" SM_LYRIC_ASSETS "/" file "\"\n.globl " U #sym "_end\n" U #sym "_end:\n.byte 0\n.text\n"); \
    extern const unsigned char sym[], sym##_end[];

EMBED(g_ly_greatvibes, "GreatVibes.ttf")
EMBED(g_ly_pinyon, "PinyonScript.ttf")
EMBED(g_ly_kaushan, "KaushanScript.ttf")
EMBED(g_ly_mrdafoe, "MrDafoe.ttf")
EMBED(g_ly_lobster, "Lobster.ttf")
EMBED(g_ly_unifraktur, "UnifrakturCook.ttf")
EMBED(g_ly_pirata, "PirataOne.ttf")
EMBED(g_ly_newrocker, "NewRocker.ttf")
EMBED(g_ly_marker, "PermanentMarker.ttf")
EMBED(g_ly_sedgwick, "SedgwickAveDisplay.ttf")
EMBED(g_ly_wetpaint, "RubikWetPaint.ttf")
EMBED(g_ly_anton, "Anton.ttf")
EMBED(g_ly_bangers, "Bangers.ttf")
EMBED(g_ly_dict, "cmudict.bin")

const LyricFontFile g_lyricFonts[] = {
    {"Kaushan Script", "BRUSH", g_ly_kaushan, g_ly_kaushan_end},
    {"Mr Dafoe", "BRUSH", g_ly_mrdafoe, g_ly_mrdafoe_end},
    {"Lobster", "BRUSH", g_ly_lobster, g_ly_lobster_end},
    {"Great Vibes", "PEN", g_ly_greatvibes, g_ly_greatvibes_end},
    {"Pinyon Script", "PEN", g_ly_pinyon, g_ly_pinyon_end},
    {"Unifraktur Cook", "BLACKLETTER", g_ly_unifraktur, g_ly_unifraktur_end},
    {"Pirata One", "BLACKLETTER", g_ly_pirata, g_ly_pirata_end},
    {"New Rocker", "BLACKLETTER", g_ly_newrocker, g_ly_newrocker_end},
    {"Permanent Marker", "GRAFFITI", g_ly_marker, g_ly_marker_end},
    {"Sedgwick Ave", "GRAFFITI", g_ly_sedgwick, g_ly_sedgwick_end},
    {"Rubik Wet Paint", "GRAFFITI", g_ly_wetpaint, g_ly_wetpaint_end},
    {"Bangers", "LOUD", g_ly_bangers, g_ly_bangers_end},
    {"Anton", "LOUD", g_ly_anton, g_ly_anton_end},
};
const int g_lyricFontCount = sizeof g_lyricFonts / sizeof g_lyricFonts[0];
const unsigned char* const g_lyricDict = g_ly_dict;
const unsigned char* const g_lyricDictEnd = g_ly_dict_end;
