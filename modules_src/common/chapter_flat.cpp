#include "chapter_flat.h"

#include <cstring>

namespace {
uint32_t put(std::string& pool, const std::string& s) {
    uint32_t off = (uint32_t)pool.size();
    pool += s;
    return off;
}
std::string get(const EpubrChapterC& c, uint32_t off, uint32_t len) {
    if ((size_t)off + len > c.pool_len) return std::string();
    return std::string(c.pool + off, len);
}
}  // namespace

void FlatChapter::build(const Chapter& ch) {
    blocks_.clear(); runs_.clear(); anchors_.clear(); links_.clear(); pool_.clear();
    for (auto& b : ch.blocks) {
        EpubrBlockC x{};
        x.kind = (uint8_t)b.kind; x.level = b.level; x.align = b.align; x.page_break = b.pageBreak ? 1 : 0;
        x.left_em = b.leftEm; x.right_em = b.rightEm; x.left_frac = b.leftFrac; x.right_frac = b.rightFrac;
        x.first_em = b.firstEm; x.first_frac = b.firstFrac; x.scale = b.scale; x.line_mul = b.lineMul;
        x.before = b.before; x.after = b.after; x.img_em = b.imgEm; x.img_frac = b.imgFrac;
        x.run0 = (uint32_t)runs_.size(); x.n_runs = (uint32_t)b.runs.size();
        x.img_off = put(pool_, b.img); x.img_len = (uint32_t)b.img.size();
        for (auto& r : b.runs) {
            EpubrRunC y{};
            y.text_off = put(pool_, r.text); y.text_len = (uint32_t)r.text.size();
            y.style = r.st; y.link = r.link; y.scale = r.scale; y.fam = r.fam;
            runs_.push_back(y);
        }
        blocks_.push_back(x);
    }
    for (auto& a : ch.anchors) {
        EpubrAnchorC x{};
        x.id_off = put(pool_, a.first); x.id_len = (uint32_t)a.first.size(); x.block = a.second;
        anchors_.push_back(x);
    }
    for (auto& l : ch.links) links_.push_back({put(pool_, l), (uint32_t)l.size()});
    c_ = EpubrChapterC{};
    c_.struct_size = sizeof(EpubrChapterC);
    c_.blocks = blocks_.data(); c_.n_blocks = (uint32_t)blocks_.size();
    c_.runs = runs_.data(); c_.n_runs = (uint32_t)runs_.size();
    c_.pool = pool_.data(); c_.pool_len = (uint32_t)pool_.size();
    c_.anchors = anchors_.data(); c_.n_anchors = (uint32_t)anchors_.size();
    c_.links = links_.data(); c_.n_links = (uint32_t)links_.size();
}

void unflatten(const EpubrChapterC& c, Chapter& out) {
    out = Chapter();
    out.blocks.reserve(c.n_blocks);
    for (uint32_t i = 0; i < c.n_blocks; ++i) {
        const EpubrBlockC& x = c.blocks[i];
        Block b;
        b.kind = (Block::Kind)x.kind; b.level = x.level; b.align = x.align; b.pageBreak = x.page_break != 0;
        b.leftEm = x.left_em; b.rightEm = x.right_em; b.leftFrac = x.left_frac; b.rightFrac = x.right_frac;
        b.firstEm = x.first_em; b.firstFrac = x.first_frac; b.scale = x.scale; b.lineMul = x.line_mul;
        b.before = x.before; b.after = x.after; b.imgEm = x.img_em; b.imgFrac = x.img_frac;
        b.img = get(c, x.img_off, x.img_len);
        for (uint32_t k = 0; k < x.n_runs && x.run0 + k < c.n_runs; ++k) {
            const EpubrRunC& y = c.runs[x.run0 + k];
            Run r;
            r.text = get(c, y.text_off, y.text_len); r.st = y.style; r.link = y.link; r.scale = y.scale; r.fam = y.fam;
            b.runs.push_back(std::move(r));
        }
        out.blocks.push_back(std::move(b));
    }
    for (uint32_t i = 0; i < c.n_anchors; ++i) out.anchors[get(c, c.anchors[i].id_off, c.anchors[i].id_len)] = c.anchors[i].block;
    for (uint32_t i = 0; i < c.n_links; ++i) out.links.push_back(get(c, c.links[i].off, c.links[i].len));
}

void FlatLayout::build(const Layout& l) {
    words_.clear(); lines_.clear(); images_.clear(); imageText_ = l.images; blockY_ = l.blockY; pool_ = l.pool;
    for (auto& w : l.words) { EpubrWordC x{}; x.x = w.x; x.off = w.off; x.len = w.len; x.style = w.style; x.px = w.px; x.link = w.link; x.fam = w.fam; words_.push_back(x); }
    for (auto& n : l.lines) {
        EpubrLineC x{};
        x.y = n.y; x.h = n.h; x.base = n.base; x.w0 = n.w0; x.n = n.n; x.kind = n.kind; x.img = n.img; x.x = n.x; x.w = n.w;
        lines_.push_back(x);
    }
    for (auto& s : imageText_) images_.push_back(s.c_str());
    c_ = EpubrLayoutC{};
    c_.struct_size = sizeof(EpubrLayoutC);
    c_.pool = pool_.data(); c_.pool_len = (uint32_t)pool_.size();
    c_.words = words_.data(); c_.n_words = (uint32_t)words_.size();
    c_.lines = lines_.data(); c_.n_lines = (uint32_t)lines_.size();
    c_.block_y = blockY_.data(); c_.n_block_y = (uint32_t)blockY_.size();
    c_.images = images_.data(); c_.n_images = (uint32_t)images_.size();
    c_.height = l.height;
}

void unflatten(const EpubrLayoutC& c, Layout& out) {
    out.clear();
    if (c.pool && c.pool_len) out.pool.assign(c.pool, c.pool_len);
    for (uint32_t i = 0; i < c.n_words; ++i) {
        const EpubrWordC& x = c.words[i];
        Word w{};
        w.x = x.x; w.off = x.off; w.len = x.len; w.style = x.style; w.px = x.px; w.link = x.link; w.fam = x.fam;
        out.words.push_back(w);
    }
    for (uint32_t i = 0; i < c.n_lines; ++i) {
        const EpubrLineC& x = c.lines[i];
        Line n{};
        n.y = x.y; n.h = x.h; n.base = x.base; n.w0 = x.w0; n.n = x.n; n.kind = x.kind; n.img = x.img; n.x = x.x; n.w = x.w;
        out.lines.push_back(n);
    }
    out.blockY.assign(c.block_y, c.block_y + c.n_block_y);
    for (uint32_t i = 0; i < c.n_images; ++i) out.images.push_back(c.images[i] ? c.images[i] : "");
    out.height = c.height;
}
