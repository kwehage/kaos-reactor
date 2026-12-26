// LSD radix sort of 24-bit keys, 4 bits per pass. A block is kSortChunks chunks of
// 256 keys; the histogram of block b for digit d lives at hist[d * blocks + b], so
// one exclusive scan over the whole array gives every block its output offsets.
layout(std140, binding = 0) uniform SortUbo {
    uint count;
    uint shift;
    uint blocks;
    uint pad;
} s;

const uint kSortThreads = 256u;
const uint kSortChunks  = 8u;
const uint kSortBlock   = kSortThreads * kSortChunks;
const uint kRadix       = 16u;
