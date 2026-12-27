#pragma once
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { const char *name, *group; const unsigned char *data, *end; } LyricFontFile;
extern const LyricFontFile g_lyricFonts[];
extern const int g_lyricFontCount;
extern const unsigned char* const g_lyricDict;      // see phonetics.cpp for the format
extern const unsigned char* const g_lyricDictEnd;
#ifdef __cplusplus
}
#endif
