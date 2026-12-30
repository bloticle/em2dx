#include "field_ranges.hpp"

#include <array>
#include <cstdio>
#include <initializer_list>
#include <limits>

using em2dx::render64::FieldRanges;

namespace {

constexpr unsigned block = 256 * 3;
using Point = std::array<float, 3>;
using Matrix = std::array<float, 16>;
constexpr Matrix identity{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
constexpr Point origin{};
enum Coverage : unsigned char { omitted, outer, both };

struct Vertex {
    Point p;
    float attributes[15]{};
};
static_assert(sizeof(Vertex) == 72);

template<class Index>
void build(FieldRanges& ranges, const std::vector<Vertex>& vertices, const std::vector<Index>& indices) {
    ranges.build(reinterpret_cast<const uint8_t*>(vertices.data()), unsigned(vertices.size()), sizeof(Vertex),
                 reinterpret_cast<const uint8_t*>(indices.data()), unsigned(indices.size()), sizeof(Index) == 4);
}

// Check each triangle once, regardless of how adjacent runs are coalesced.
// Fallback paths must preserve the original draw as a single submission.
bool expect(const FieldRanges& ranges, unsigned first, unsigned count, int base,
            const Matrix& world, const Point& eye, std::initializer_list<Coverage> expected,
            bool fallback = false) {
    std::vector<Coverage> actual(count/3, omitted);
    unsigned calls = 0;
    bool valid = true;
    ranges.emit(world.data(), eye.data(), first, count, base, [&](unsigned start, unsigned length, bool outerOnly) {
        ++calls;
        if (!length || start < first || start-first > count || length > count-(start-first) ||
            (start-first)%3 || length%3) {
            valid = false;
            return;
        }
        for (unsigned i = start-first; i < start-first+length; i += 3) {
            if (actual[i/3] != omitted) valid = false;
            actual[i/3] = outerOnly ? outer : both;
        }
    });
    if (!valid || (fallback && calls != 1) || (!count && calls)) return false;
    if (!fallback && expected.size() != (count+block-1)/block) return false;
    for (unsigned i = 0; i < actual.size(); ++i) {
        Coverage want = fallback ? both : expected.begin()[i/256];
        if (actual[i] != want) {
            std::printf("triangle %u expected %u got %u\n",i,unsigned(want),unsigned(actual[i]));
            return false;
        }
    }
    return true;
}

#define CHECK(test) do { if (!(test)) { std::printf("field range failure at line %d\n",__LINE__); return 1; } } while (0)

int partitions() {
    FieldRanges ranges;
    // Boundaries in both directions, a missing middle block and a one-triangle tail.
    std::vector<Vertex> vertices{{{0,0,0}}, {{0,-12.38f,0}}, {{12.40f,0,0}},
                                 {{0,0,-24.76f}}, {{-24.80f,0,0}}, {{0,0,42}}};
    std::vector<uint16_t> indices;
    constexpr uint16_t order[]{0,1,2,3,4,5,2};
    vertices[4].attributes[0]=std::numeric_limits<float>::quiet_NaN();
    for (uint16_t vertex : order) indices.insert(indices.end(),block,vertex);
    indices.insert(indices.end(),3,0);
    const unsigned count = unsigned(indices.size());
    build(ranges,vertices,indices);
    CHECK(expect(ranges,0,count,0,identity,origin,{both,both,outer,outer,omitted,omitted,outer,both}));
    CHECK(expect(ranges,0,count,0,identity,{100,0,0},
                 {omitted,omitted,omitted,omitted,omitted,omitted,omitted,omitted}));
    CHECK(expect(ranges,0,0,0,identity,origin,{}));
    CHECK(expect(ranges,block,2*block,0,identity,origin,{},true));
    CHECK(expect(ranges,0,count-3,0,identity,origin,{},true));
    for (int base : {-1,1}) CHECK(expect(ranges,0,count,base,identity,origin,{},true));

    // A bad final index invalidates all earlier bounds on this reused object.
    indices.back() = uint16_t(vertices.size());
    build(ranges,vertices,indices);
    CHECK(expect(ranges,0,count,0,identity,origin,{},true));
    indices.resize(2*block-3);
    build(ranges,vertices,indices);
    CHECK(expect(ranges,0,unsigned(indices.size()),0,identity,{100,0,0},{},true));
    return 0;
}

int tightlyPacked() {
    FieldRanges ranges;
    Point positions[]={{0,0,30},{0,0,20}};
    std::vector<uint16_t> indices(2*block,0);
    std::fill_n(indices.begin()+block,block,1);
    auto scan=[&] {
        ranges.build(reinterpret_cast<const uint8_t*>(positions),2,sizeof(Point),
                     reinterpret_cast<const uint8_t*>(indices.data()),unsigned(indices.size()),false);
    };
    scan();
    CHECK(expect(ranges,0,2*block,0,identity,origin,{omitted,outer}));
    positions[0][0]=-std::numeric_limits<float>::infinity();
    scan();
    CHECK(expect(ranges,0,2*block,0,identity,origin,{},true));
    return 0;
}

int transforms() {
    FieldRanges ranges;
    // Force 32-bit indexing above 65535. Ignore the unused geometry at zero.
    constexpr unsigned first = 65536;
    std::vector<Vertex> vertices(first+4);
    vertices[first].p   = {14,0,0};
    vertices[first+1].p = {10,0,0};
    vertices[first+2].p = {-4,1,0};
    vertices[first+3].p = {0,0,46};
    std::vector<uint32_t> indices(block*3+51,first);
    std::fill_n(indices.begin()+block,block,first+1);
    // One vertex of the last triangle pulls this entire block into the near grid.
    indices[3*block-1] = first+2;
    std::fill(indices.begin()+3*block,indices.end(),first+3);
    build(ranges,vertices,indices);
    const unsigned count = unsigned(indices.size());
    const Matrix world{0,-2,0,0, 3,1,0,0, 0,0,.5f,0, 17,-1860,58,1};
    const Point eye{17,-1860,58};
    CHECK(expect(ranges,0,count,0,world,eye,{omitted,outer,both,outer}));
    CHECK(expect(ranges,0,count,0,identity,origin,{outer,both,both,omitted}));

    // Non-finite inputs cannot justify discarding a triangle.
    auto invalid = world;
    invalid[14] = std::numeric_limits<float>::infinity();
    CHECK(expect(ranges,0,count,0,invalid,eye,{both,both,both,both}));
    vertices[first+3].p[2] = std::numeric_limits<float>::quiet_NaN();
    build(ranges,vertices,indices);
    CHECK(expect(ranges,0,count,0,world,eye,{},true));
    // Exactly 512 triangles qualifies even after an invalid build.
    indices.resize(block*2);
    build(ranges,vertices,indices);
    CHECK(expect(ranges,0,block*2,0,world,eye,{omitted,outer}));
    return 0;
}

} // namespace

int main() {
    if (partitions() || tightlyPacked() || transforms()) return 1;
    std::puts("Field range coverage, tails, transforms and fallback checks passed");
    return 0;
}
