#pragma once
// Datamosh. Works the way a broken video codec does: the picture is carried forward by block
// motion vectors instead of being replaced by new frames. One MoshState per block on the timeline.
#include "project.h"

struct SwsContext;

namespace sm {

class MoshState {
public:
    MoshState() = default;
    ~MoshState();
    MoshState(const MoshState&) = delete;
    MoshState& operator=(const MoshState&) = delete;
    struct Step {
        FxType type; const float* p;
        float fade = 1;          // below 1, blocks return to the clean picture
        int64_t frame = 0;       // frames since the block started
        int advance = 1;         // frames covered by this step (more than 1 when preview drops frames)
        double fps = 30;
        bool cut = false;        // the picture underneath switched clips
        bool cutAhead = false;   // melt: wait for a cut later in this block
    };
    void reset();
    void step(Frame& io, const Step& s);
private:
    struct Mv { float x, y; };
    void motion(const Frame& cur);
    Mv at(int px, int py) const;
    int w_ = 0, h_ = 0, sw_ = 0, sh_ = 0, gw_ = 0, gh_ = 0;
    bool have_ = false, melted_ = false;
    int64_t grabbed_ = 0;
    std::vector<uint8_t> small_, smallPrev_;
    std::vector<Mv> mv_, hold_;
    std::vector<uint8_t> held_, prev_, next_;
    SwsContext* sws_ = nullptr;
};

}  // namespace sm
