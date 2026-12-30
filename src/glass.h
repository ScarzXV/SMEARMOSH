#pragma once
// The picture behind the frosted panels: the live art, blurred, brightened evenly and tinted by the theme.
#include "theme.h"

class Backdrop {
public:
    ~Backdrop();
    bool init();            // needs a GL 3.3 context; false = panels are drawn as plain colors
    // art: texture with its top row at v=1. w, h: window in pixels.
    void render(unsigned art, float artAspect, bool hasArt, int w, int h, const ui::Theme& t, double time, float dt);
    unsigned page() const { return page_.tex; }     // behind everything
    unsigned glass() const { return glass_.tex; }   // inside the panels, lined up with the page
private:
    struct Target { unsigned tex = 0, fbo = 0; int w = 0, h = 0; };
    bool make(Target& t, int w, int h, bool hdr);
    void pass(unsigned prog, unsigned src, const Target& dst, float dx, float dy);
    unsigned grab_ = 0, blur_ = 0, mix_ = 0, vao_ = 0;
    Target shot_, slow_, a_, b_, wide_, page_, glass_;
    float art_ = 0, wait_ = 0;
    bool ok_ = false, first_ = true;
};
