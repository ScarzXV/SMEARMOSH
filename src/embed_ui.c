// Fonts of the interface, linked into the program as raw files.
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
    __asm__(SEC ".balign 16\n.globl " U #sym "\n" U #sym ":\n.incbin \"" SM_UI_ASSETS "/" file "\"\n.globl " U #sym "_end\n" U #sym "_end:\n.byte 0\n.text\n");

EMBED(g_ui_text, "Figtree-Medium.ttf")
EMBED(g_ui_bold, "Figtree-SemiBold.ttf")
EMBED(g_ui_title, "Syne-ExtraBold.ttf")
EMBED(g_ui_icons, "icons.ttf")
