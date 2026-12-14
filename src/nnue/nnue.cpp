#define INCBIN_STYLE INCBIN_STYLE_CAMEL
#include "incbin.h"

#ifdef EVALFILE
INCBIN(NNUEWeights, EVALFILE);
#else
// No embedded network - falls back to file loading at runtime
extern const unsigned char gNNUEWeightsData[] = {};
extern const unsigned int  gNNUEWeightsSize   = 0;
#endif

#include "nnue.h"

#include "board/board.h"
#include "core/bitboard.h"
#include "core/move.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <ios>

// Global game board, declared in uci.cpp
extern Board board;

std::string nnue_path = "nn-30557b54a85acd15-v3.nnue"; // Default NNUE

// Network storage
alignas(64) static int16_t network_weights_storage[INPUT_SIZE * NUM_KING_BUCKETS][HIDDEN_SIZE];
const int16_t (*network_weights)[HIDDEN_SIZE] = network_weights_storage;
int16_t network_biases[HIDDEN_SIZE] = {};
alignas(64) int16_t output_weights[NUM_OUTPUT_BUCKETS][2 * HIDDEN_SIZE] = {};
int16_t output_bias[NUM_OUTPUT_BUCKETS] = {};

// Finny tables
thread_local std::array<std::array<AccumulatorCacheEntry, 2>, 64> accumulator_cache;

template <Side Persp>
void Accumulator::refreshPerspective(const Board& board) {
    AccumulatorCacheEntry& entry = accumulator_cache[king_sq[Persp]][Persp];

    if (entry.initialized) { // Use the accumulator cache
        // Seed from the cached baseline, then apply a symmetric difference
        loadPerspective(Persp, entry.accumulator);
        for (int pc = WHITE_PAWN; pc <= BLACK_KING; pc++) {
            const Piece piece = static_cast<Piece>(pc);
            const BitBoard cache_bb = entry.piece_bb[pc];
            const BitBoard board_bb = board.getPieceBB(piece);

            BitBoard removed = cache_bb & ~board_bb;
            while (removed) {
                subPerspective<Persp>(makeDefaultPiece(piece), getPieceSide(piece), static_cast<Square>(popLSB(removed)));
            }

            BitBoard added = board_bb & ~cache_bb;
            while (added) {
                addPerspective<Persp>(makeDefaultPiece(piece), getPieceSide(piece), static_cast<Square>(popLSB(added)));
            }
        }
    } else {
        for (size_t i = 0; i < HIDDEN_SIZE; i++) {
            accumulator[Persp][i] = network_biases[i];
        }

        for (uint8_t sq = 0; sq < 64; sq++) {
            const Piece pc = board.pieceAt(sq);
            if (pc == NO_PIECE) {
                continue;
            }

            addPerspective<Persp>(makeDefaultPiece(pc), getPieceSide(pc), static_cast<Square>(sq));
        }
    }

    storePerspective(Persp, entry.accumulator);
    for (int pc = WHITE_PAWN; pc <= BLACK_KING; pc++) {
        entry.piece_bb[pc] = board.getPieceBB(static_cast<Piece>(pc));
    }

    entry.initialized = true;
}

// Force template specialization
template void Accumulator::refreshPerspective<WHITE>(const Board& board);
template void Accumulator::refreshPerspective<BLACK>(const Board& board);

void Accumulator::refresh(const Board& board) {
    king_sq[WHITE] = static_cast<uint8_t>(getLSB(board.getPieceBB(WHITE_KING)));
    king_sq[BLACK] = static_cast<uint8_t>(getLSB(board.getPieceBB(BLACK_KING)));

    refreshPerspective<WHITE>(board);
    refreshPerspective<BLACK>(board);

    accumulator_dirty = false;
}

int evaluate(const Board& board) {
    board.accumulatorPropagate(); // Bring the top accumulator up to date along the lazy chain
    Accumulator& accum = board.getAccumulator();
    const uint8_t piece_count = bitCount(board.getOcc(BOTH));
    return accum.evaluate(board.getSTM(), outputBucket(piece_count)) * NNUE_WEIGHT_SCALAR / 100;
}

namespace {
constexpr size_t FT_WEIGHT_COUNT = INPUT_SIZE * HIDDEN_SIZE * NUM_KING_BUCKETS;
constexpr size_t FT_BIAS_COUNT = HIDDEN_SIZE;
constexpr size_t OUT_WEIGHT_COUNT = NUM_OUTPUT_BUCKETS * 2 * HIDDEN_SIZE;
constexpr size_t OUT_BIAS_COUNT = NUM_OUTPUT_BUCKETS;
constexpr size_t EXPECTED_BYTES = (FT_WEIGHT_COUNT + FT_BIAS_COUNT + OUT_WEIGHT_COUNT + OUT_BIAS_COUNT) * sizeof(std::int16_t);

// Bullet pads the dumped Parameters struct to a 64-byte boundary, so we accept either the exact count OR to the next 64 bytes
constexpr size_t ALIGN_BYTES = 64;
constexpr size_t EXPECTED_BYTES_PADDED = (EXPECTED_BYTES + ALIGN_BYTES - 1) / ALIGN_BYTES * ALIGN_BYTES;

// Board construction can cache accumulators before the network is loaded
// So both construction and loading a new network requires invalidating the accumulator cache
void refreshAfterNetworkLoad() {
    for (auto& square : accumulator_cache) {
        for (auto& entry : square) {
            entry.initialized = false;
        }
    }
    
    board.refreshAccumulator();
}

bool readExact(std::ifstream& in, void* dst, std::size_t bytes) {
    in.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(bytes));
    return in.gcount() == static_cast<std::streamsize>(bytes);
}
} // namespace

bool loadNNUEFromMemory(const unsigned char* data, size_t size) {
    if (!data || size == 0) {
        return false;
    }
    if (size != EXPECTED_BYTES && size != EXPECTED_BYTES_PADDED) {
        std::fprintf(stderr, "loadNNUE: embedded size mismatch (%zu bytes, expected %zu or %zu padded)\n",
                     size, EXPECTED_BYTES, EXPECTED_BYTES_PADDED);
        return false;
    }

    const char* ptr = reinterpret_cast<const char*>(data);
    if (reinterpret_cast<std::uintptr_t>(ptr) % alignof(vepi16) == 0) {
        network_weights = reinterpret_cast<const int16_t (*)[HIDDEN_SIZE]>(ptr);
    } else {
        std::memcpy(network_weights_storage, ptr, FT_WEIGHT_COUNT * sizeof(int16_t));
        network_weights = network_weights_storage;
    }
    ptr += FT_WEIGHT_COUNT * sizeof(int16_t);
    std::memcpy(network_biases, ptr, FT_BIAS_COUNT * sizeof(int16_t));
    ptr += FT_BIAS_COUNT * sizeof(int16_t);
    std::memcpy(output_weights, ptr, OUT_WEIGHT_COUNT * sizeof(int16_t));
    ptr += OUT_WEIGHT_COUNT * sizeof(int16_t);
    std::memcpy(output_bias, ptr, OUT_BIAS_COUNT * sizeof(int16_t));
    refreshAfterNetworkLoad();
    
    return true;
}

bool loadNNUE(const std::filesystem::path& path) {
    std::error_code ec;
    const auto file_size = std::filesystem::file_size(path, ec);

    if (ec) {
        std::fprintf(stderr, "loadNNUE: cannot stat %s (%s)\n", path.string().c_str(), ec.message().c_str());
        return false;
    }

    if (file_size != EXPECTED_BYTES && file_size != EXPECTED_BYTES_PADDED) {
        std::fprintf(
            stderr, "loadNNUE: size mismatch for %s - got %llu bytes, expected %zu (or %zu padded; INPUT_SIZE=%zu HIDDEN_SIZE=%zu int16)\n", path.string().c_str(),
            static_cast<unsigned long long>(file_size), EXPECTED_BYTES, EXPECTED_BYTES_PADDED, static_cast<size_t>(INPUT_SIZE), static_cast<size_t>(HIDDEN_SIZE)
        );
        if (file_size > 2 && (file_size - 2) % 1542 == 0) {
            std::fprintf(stderr, "  Implied HIDDEN_SIZE = %llu (int16 bullet format)\n", static_cast<unsigned long long>((file_size - 2) / 1542));
        }

        return false;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return false;
    }

    in.exceptions(std::ios::badbit);

    if (!readExact(in, network_weights_storage, FT_WEIGHT_COUNT * sizeof(std::int16_t))) {
        return false;
    }
    network_weights = network_weights_storage;
    if (!readExact(in, network_biases, FT_BIAS_COUNT * sizeof(std::int16_t))) {
        return false;
    }
    if (!readExact(in, output_weights, OUT_WEIGHT_COUNT * sizeof(std::int16_t))) {
        return false;
    }
    if (!readExact(in, output_bias, OUT_BIAS_COUNT * sizeof(std::int16_t))) {
        return false;
    }

    refreshAfterNetworkLoad();
    return true;
}
