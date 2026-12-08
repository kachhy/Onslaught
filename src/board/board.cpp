#include "board.h"
#include "core/types.h"
#include "hash/zobrist.h"
#include "movegen/attacks.h"
#include "uci/uci.h"
#include <cassert>
#include <iostream>
#include <sstream>

static castling_info make_default_castling() {
    castling_info info;

    info.king_target[0] = G1;
    info.king_target[2] = G8;
    info.king_target[1] = C1;
    info.king_target[3] = C8;

    info.rook_target[0] = F1;
    info.rook_target[2] = F8;
    info.rook_target[1] = D1;
    info.rook_target[3] = D8;

    info.rstart[0] = H1;
    info.rstart[1] = A1;
    info.rstart[2] = H8;
    info.rstart[3] = A8;

    info.occ[0] = 0x6000000000000000;
    info.occ[1] = 0x0E00000000000000;
    info.occ[2] = 0x0000000000000060;
    info.occ[3] = 0x000000000000000E;

    info.threat[0] = 0x6000000000000000;
    info.threat[1] = 0x0C00000000000000;
    info.threat[2] = 0x0000000000000060;
    info.threat[3] = 0x000000000000000C;

    info.kstart[0] = E1;
    info.kstart[1] = E8;

    return info;
}

castling_info generate_castling_info(int king_file, int kingside_rook_file, int queenside_rook_file) {
    castling_info info;

    info.kstart[0] = (Square)(A1 + king_file);
    info.kstart[1] = (Square)(A8 + king_file);

    info.rstart[0] = (Square)(A1 + kingside_rook_file);
    info.rstart[1] = (Square)(A1 + queenside_rook_file);
    info.rstart[2] = (Square)(A8 + kingside_rook_file);
    info.rstart[3] = (Square)(A8 + queenside_rook_file);

    // Kingside threat and king occ
    for (int i = king_file; i <= kingside_rook_file; i++) {
        setBit(info.threat[0], A1 + i);
        setBit(info.threat[2], A8 + i);
        setBit(info.occ[0], A1 + i);
        setBit(info.occ[2], A8 + i);

        // Don't check king square itself for occupancy
        if (i == king_file) {
            popBit(info.occ[0], A1 + i);
            popBit(info.occ[2], A8 + i);
        }
    }

    // Queenside threat and king occ
    for (int i = queenside_rook_file; i <= king_file; i++) {
        setBit(info.threat[1], A1 + i);
        setBit(info.threat[3], A8 + i);
        setBit(info.occ[1], A1 + i);
        setBit(info.occ[3], A8 + i);

        // Don't check king square itself for occupancy
        if (i == king_file) {
            popBit(info.occ[1], A1 + i);
            popBit(info.occ[3], A8 + i);
        }
    }

    // Kingside rook occ
    for (int i = king_file; i <= kingside_rook_file; i++) {
        setBit(info.occ[0], A1 + i);
        setBit(info.occ[2], A8 + i);

        // Don't check rook square for occupancy
        if (i == kingside_rook_file) {
            popBit(info.occ[0], A1 + i);
            popBit(info.occ[2], A8 + i);
        }
    }

    // Queenside rook occ
    for (int i = queenside_rook_file; i <= king_file; i++) {
        setBit(info.occ[1], A1 + i);
        setBit(info.occ[3], A8 + i);
        
        // Don't check rook square for occupancy
        if (i == kingside_rook_file) {
            popBit(info.occ[1], A1 + i);
            popBit(info.occ[3], A8 + i);
        }
    }
    
    info.king_target[0] = G1;
    info.king_target[2] = G8;
    info.king_target[1] = C1;
    info.king_target[3] = C8;

    info.rook_target[0] = F1;
    info.rook_target[2] = F8;
    info.rook_target[1] = D1;
    info.rook_target[3] = D8;

    return info;
}

castling_info castling = make_default_castling();
const castling_info default_castling = make_default_castling();

Board::Board() { loadFEN("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"); }

Board::Board(const std::string& fen) { loadFEN(fen); }

void Board::setPieceBoard() {
    memset(piece_board, 0, sizeof(piece_board)); // TODO: unclear if we need this -> test

    for (uint8_t i = 0; i < 64; i++) {
        piece_board[i] = pieceAt(i, true);
    }
}

void Board::setOcc() {
    // Set white occupancy
    for (uint8_t p = WHITE_PAWN; p <= WHITE_KING; p++) {
        occ[WHITE] |= piece_bb[p];
        occ[BOTH] |= piece_bb[p];
    }

    // Set black occupancy
    for (uint8_t p = BLACK_PAWN; p <= BLACK_KING; p++) {
        occ[BLACK] |= piece_bb[p];
        occ[BOTH] |= piece_bb[p];
    }
}

Piece Board::pieceAt(uint8_t sq, bool reset) const {
    if (reset) {
        if (!getBit(occ[BOTH], sq)) {
            return NO_PIECE;
        }
        for (uint8_t p = WHITE_PAWN; p <= BLACK_KING; p++) {
            if (getBit(piece_bb[p], sq)) {
                return static_cast<Piece>(p);
            }
        }

        return NO_PIECE; // Exceptional state
    }

    return piece_board[sq];
}

std::string Board::getCastlingString() const {
    std::string out = "";
    if (castling & WHITE_KS) {
        out += c960 ? 'A' + getFile(::castling.rstart[0]) : 'K';
    } else {
        out += '-';
    }

    if (castling & WHITE_QS) {
        out += c960 ? 'A' + getFile(::castling.rstart[1]) : 'Q';
    } else {
        out += '-';
    }

    if (castling & BLACK_KS) {
        out += c960 ? 'a' + getFile(::castling.rstart[2]) : 'k';
    } else {
        out += '-';
    }

    if (castling & BLACK_QS) {
        out += c960 ? 'a' + getFile(::castling.rstart[3]) : 'q';
    } else {
        out += '-';
    }

    return out;
}

std::string Board::toFEN() const {
    std::string out = "";

    // Piece placement (ranks 8 -> 1)
    for (int rank = 0; rank < 8; ++rank) {
        int empty = 0;
        for (int file = 0; file < 8; ++file) {
            uint8_t sq = static_cast<uint8_t>(rank * 8 + file);
            Piece p = piece_board[sq];

            if (p == NO_PIECE) {
                ++empty;
                continue;
            }
            if (empty > 0) {
                out += static_cast<char>('0' + empty);
                empty = 0;
            }

            switch (p) {
            case WHITE_PAWN: out += 'P'; break;
            case WHITE_KNIGHT: out += 'N'; break;
            case WHITE_BISHOP: out += 'B'; break;
            case WHITE_ROOK: out += 'R'; break;
            case WHITE_QUEEN: out += 'Q'; break;
            case WHITE_KING: out += 'K'; break;
            case BLACK_PAWN: out += 'p'; break;
            case BLACK_KNIGHT: out += 'n'; break;
            case BLACK_BISHOP: out += 'b'; break;
            case BLACK_ROOK: out += 'r'; break;
            case BLACK_QUEEN: out += 'q'; break;
            case BLACK_KING: out += 'k'; break;
            default: break;
            }
        }

        if (empty > 0) {
            out += static_cast<char>('0' + empty);
        }
        if (rank < 7) {
            out += '/';
        }
    }

    // Active color
    out += ' ';
    out += (stm == WHITE ? 'w' : 'b');

    // Castling rights
    out += ' ';
    if (castling == 0) {
        out += '-';
    } else {
        if (castling & WHITE_KS) {
            out += c960 ? 'A' + getFile(::castling.rstart[0]) : 'K';
        }
        if (castling & WHITE_QS) {
            out += c960 ? 'A' + getFile(::castling.rstart[1]) : 'Q';
        }
        if (castling & BLACK_KS) {
            out += c960 ? 'a' + getFile(::castling.rstart[2]) : 'k';
        }
        if (castling & BLACK_QS) {
            out += c960 ? 'a' + getFile(::castling.rstart[3]) : 'q';
        }
    }

    // En-passant
    out += ' ';
    if (ep_square == NO_SQUARE) {
        out += '-';
    } else {
        out += board_coords[ep_square];
    }

    // Halfmove and fullmove counters
    out += ' ';
    out += std::to_string(static_cast<int>(fmr));
    out += ' ';
    out += std::to_string(move_number);

    return out;
}

void Board::printBoard() const {
    for (int8_t i = 0; i < 64; i++) {
        if (i % 8 == 0) {
            std::cout << "\n" << (8 - (i >> 3)) << " ";
        }
        switch (pieceAt(i)) {
        case WHITE_PAWN: std::cout << "P "; break;
        case WHITE_KNIGHT: std::cout << "N "; break;
        case WHITE_BISHOP: std::cout << "B "; break;
        case WHITE_ROOK: std::cout << "R "; break;
        case WHITE_QUEEN: std::cout << "Q "; break;
        case WHITE_KING: std::cout << "K "; break;
        case BLACK_PAWN: std::cout << "p "; break;
        case BLACK_KNIGHT: std::cout << "n "; break;
        case BLACK_BISHOP: std::cout << "b "; break;
        case BLACK_ROOK: std::cout << "r "; break;
        case BLACK_QUEEN: std::cout << "q "; break;
        case BLACK_KING: std::cout << "k "; break;
        case NO_PIECE: std::cout << ". "; break;
        }
    }
    std::cout << "\n  a b c d e f g h\n"
              << "\nTurn: " << (stm == WHITE ? "White" : "Black") << "\nEP Square: " << board_coords[ep_square] << "\nCastling: " << getCastlingString()
              << "\nZobrist: " << zobrist_hash << "\nPawn hash: " << pawn_hash << "\nPhase: " << phase_score << "\n"
              << std::endl;
}

void Board::clear() {
    memset(piece_bb, 0, sizeof(piece_bb));
    memset(occ, 0, sizeof(occ));
    history_ply = 0;

    threatened_by[WHITE] = 0ULL;
    threatened_by[BLACK] = 0ULL;
    material_pst_score = Score();

    // Turns
    stm = WHITE;
    xstm = BLACK;

    // Counters
    move_number = 1;
    fmr = 0;

    // EP squares and Castling rights
    ep_square = NO_SQUARE;
    castling = 0xF;

    for (uint8_t i = 0; i < 64; i++) {
        castling_rights[i] = 0xf;
    }

    // White king and rooks
    castling_rights[::castling.kstart[0]] = 0xf ^ (WHITE_KS | WHITE_QS);
    castling_rights[::castling.rstart[0]] = 0xf ^ WHITE_KS;
    castling_rights[::castling.rstart[1]] = 0xf ^ WHITE_QS;

    // Black king and rooks
    castling_rights[::castling.kstart[1]] = 0xf ^ (BLACK_KS | BLACK_QS);
    castling_rights[::castling.rstart[2]] = 0xf ^ BLACK_KS;
    castling_rights[::castling.rstart[3]] = 0xf ^ BLACK_QS;

    // Accumulator state
    acc_ply = 0;
}

bool Board::loadFEN(const std::string& fen) {
    clear();

    std::istringstream iss(fen);
    std::string placement, active, castling_str, ep_str, halfmove_str, fullmove_str;

    if (!(iss >> placement >> active >> castling_str >> ep_str)) {
        return false;
    }

    iss >> halfmove_str;
    iss >> fullmove_str;

    Square king_squares[2];

    // Parse piece placement (ranks 8 -> 1)
    int rank = 0;
    int file = 0;
    for (char c : placement) {
        if (c == '/') {
            ++rank;
            file = 0;
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(c))) {
            file += c - '0';
            continue;
        }

        if (file >= 8 || rank > 7) {
            return false; // malformed
        }

        uint8_t sq = static_cast<uint8_t>(rank * 8 + file);
        switch (c) {
        case 'P': setBit(piece_bb[WHITE_PAWN], sq); break;
        case 'N': setBit(piece_bb[WHITE_KNIGHT], sq); break;
        case 'B': setBit(piece_bb[WHITE_BISHOP], sq); break;
        case 'R': setBit(piece_bb[WHITE_ROOK], sq); break;
        case 'Q': setBit(piece_bb[WHITE_QUEEN], sq); break;
        case 'K': setBit(piece_bb[WHITE_KING], sq); king_squares[0] = (Square)sq; break;
        case 'p': setBit(piece_bb[BLACK_PAWN], sq); break;
        case 'n': setBit(piece_bb[BLACK_KNIGHT], sq); break;
        case 'b': setBit(piece_bb[BLACK_BISHOP], sq); break;
        case 'r': setBit(piece_bb[BLACK_ROOK], sq); break;
        case 'q': setBit(piece_bb[BLACK_QUEEN], sq); break;
        case 'k': setBit(piece_bb[BLACK_KING], sq); king_squares[1] = (Square)sq; break;
        default: return false;
        }

        ++file;
    }

    // Active color
    if (active == "w") {
        stm = WHITE;
        xstm = BLACK;
    } else if (active == "b") {
        stm = BLACK;
        xstm = WHITE;
    } else {
        return false;
    }

    // Castling rights: KQkq -> bits 1,2,4,8
    castling = 0;
    if (castling_str != "-") {
        if (c960) {
            
            int king_file = -1;
            int rook_files[2] = { -1, -1 };
            for (char ch : castling_str) {
                if (ch == 'k' || ch == 'K' || ch == 'q' || ch == 'Q') {
                    ::castling = make_default_castling();
                    break;
                }

                if (std::islower(ch)) {
                    if (king_file != -1) { assert(king_file == getFile(king_squares[1])); }
                    king_file = getFile(king_squares[1]);

                    int rook_file = (int)(ch - 'a');
                    if (rook_file < king_file) { // queenside rook
                        if (rook_files[1] != -1) { assert(rook_files[1] == rook_file); }
                        rook_files[1] = rook_file;
                        castling |= BLACK_QS;
                    } else { // kingside rook
                        if (rook_files[0] != -1) { assert(rook_files[0] == rook_file); }
                        rook_files[0] = rook_file;
                        castling |= BLACK_KS;
                    }
                } else {
                    if (king_file != -1) { assert(king_file == getFile(king_squares[0])); }
                    king_file = getFile(king_squares[0]);

                    int rook_file = (int)(ch - 'A');
                    if (rook_file < king_file) { // queenside rook
                        if (rook_files[1] != -1) { assert(rook_files[1] == rook_file); }
                        rook_files[1] = rook_file;
                        castling |= WHITE_QS;
                    } else { // kingside rook
                        if (rook_files[0] != -1) { assert(rook_files[0] == rook_file); }
                        rook_files[0] = rook_file;
                        castling |= WHITE_KS;
                    }
                }
            }
            
            if (rook_files[0] == -1) { rook_files[0] = 7; };
            if (rook_files[1] == -1) { rook_files[1] = 0; };
            ::castling = generate_castling_info(king_file, rook_files[0], rook_files[1]);

        } else {
            for (char ch : castling_str) {
                switch (ch) {
                case 'K': castling |= WHITE_KS; break;
                case 'Q': castling |= WHITE_QS; break;
                case 'k': castling |= BLACK_KS; break;
                case 'q': castling |= BLACK_QS; break;
                default: break;
                }
            }
            ::castling = make_default_castling();
        }
    }

    // En-passant
    if (ep_str == "-") {
        ep_square = NO_SQUARE;
    } else if (ep_str.size() == 2 && ep_str[0] >= 'a' && ep_str[0] <= 'h' && ep_str[1] >= '1' && ep_str[1] <= '8') {
        int f = ep_str[0] - 'a';
        int r = '8' - ep_str[1];
        ep_square = static_cast<Square>(r * 8 + f);
    } else {
        return false;
    }

    // Halfmove clock
    if (!halfmove_str.empty()) {
        try {
            fmr = static_cast<uint8_t>(std::stoi(halfmove_str));
        } catch (...) {
            fmr = 0;
        }
    }

    // Fullmove number
    if (!fullmove_str.empty()) {
        try {
            move_number = static_cast<uint32_t>(std::stoul(fullmove_str));
        } catch (...) {
            move_number = 1;
        }
    }

    setOcc();
    setPieceBoard();
    setSpecials();
    setPhase();
    refreshMaterialPST();
    refreshZobrist();
    accumulator_stack[acc_ply].refresh(*this);

    return true;
}

BitBoard Board::getOcc(Side side) const { return occ[side]; }

BitBoard Board::getDiscoveryAttacks(const Square sq, const Side side) const {
    BitBoard bishop_attacks = getPieceAttacks(static_cast<Piece>(BISHOP), sq, occ[BOTH]);
    BitBoard rook_attacks = getPieceAttacks(static_cast<Piece>(ROOK), sq, occ[BOTH]);
    BitBoard bishops = piece_bb[makePiece(BISHOP, side == WHITE ? BLACK : WHITE)] & ~bishop_attacks;
    BitBoard rooks = piece_bb[makePiece(ROOK, side == WHITE ? BLACK : WHITE)] & ~rook_attacks;
    return (bishops & getPieceAttacks(static_cast<Piece>(BISHOP), sq, occ[BOTH] & ~bishop_attacks)) |
           (rooks & getPieceAttacks(static_cast<Piece>(ROOK), sq, occ[BOTH] & ~rook_attacks));
}

void Board::accumulatorPropagate() const { // Update the top accumulator by walking the lazy chain
    int clean = acc_ply;
    while (clean > 0 && accumulator_stack[clean].accumulator_dirty) {
        clean--;
    }

    for (int k = clean + 1; k <= acc_ply; k++) { // note: <= acc_ply (compute target too)
        accumulator_stack[k].applyDelta(accumulator_stack[k - 1]);
    }
}

static inline BitBoard mirrorRanks(BitBoard bb) { return __builtin_bswap64(bb); }

viriformat::PackedBoard Board::toPackedBoard(int score, uint8_t result) const {
    viriformat::PackedBoard pb = {};
    const BitBoard lerf_occ = mirrorRanks(occ[BOTH]); // Viriformat expects LERF
    pb.occ_bb = lerf_occ;

    uint8_t i = 0;
    BitBoard temp_occ = lerf_occ;

    while (temp_occ) {
        const uint8_t lerf_sq = popLSB(temp_occ);
        const uint8_t sq = lerf_sq ^ 56; // back to our internal Square indexing
        const Piece p = pieceAt(sq);

        uint8_t type = makeDefaultPiece(p) & 0x7;
        // Viriformat marks castling-eligible rooks with type code 6, rather than 3
        if (type == ROOK) {
            if ((sq == ::castling.rstart[1] && (castling & WHITE_QS)) || (sq == ::castling.rstart[0] && (castling & WHITE_KS))
                || (sq == ::castling.rstart[3] && (castling & BLACK_QS)) || (sq == ::castling.rstart[2] && (castling & BLACK_KS))) {
                type = 6;
            }
        }

        uint8_t piece = type;
        if (p > WHITE_KING) {
            piece |= 0x8;
        }

        if (i & 1) {
            pb.pieces[i / 2] |= piece << 4;
        } else {
            pb.pieces[i / 2] = piece;
        }

        i++;
    }

    pb.stm_ep_sq = ep_square == NO_SQUARE ? 64 : static_cast<uint8_t>(ep_square ^ 56);
    pb.stm_ep_sq |= (stm == BLACK) ? 0x80 : 0x00;

    pb.halfmove = fmr;
    pb.fullmove = move_number;

    pb.score = score;
    pb.result = result;

    return pb;
}

uint64_t Board::probeWDL() {
    return tb_probe_wdl(
        mirrorRanks(occ[WHITE]), mirrorRanks(occ[BLACK]), mirrorRanks(piece_bb[WHITE_KING] | piece_bb[BLACK_KING]),
        mirrorRanks(piece_bb[WHITE_QUEEN] | piece_bb[BLACK_QUEEN]), mirrorRanks(piece_bb[WHITE_ROOK] | piece_bb[BLACK_ROOK]),
        mirrorRanks(piece_bb[WHITE_BISHOP] | piece_bb[BLACK_BISHOP]), mirrorRanks(piece_bb[WHITE_KNIGHT] | piece_bb[BLACK_KNIGHT]),
        mirrorRanks(piece_bb[WHITE_PAWN] | piece_bb[BLACK_PAWN]), ep_square == NO_SQUARE ? 0 : (ep_square ^ 56), stm == WHITE ? PYRRHIC_WHITE : PYRRHIC_BLACK
    );
}

bool Board::probeDTZ(TbRootMoves& results, bool has_repeated) { // Meant to be used at the root node only
    return tb_probe_root_dtz(
               mirrorRanks(occ[WHITE]), mirrorRanks(occ[BLACK]), mirrorRanks(piece_bb[WHITE_KING] | piece_bb[BLACK_KING]),
               mirrorRanks(piece_bb[WHITE_QUEEN] | piece_bb[BLACK_QUEEN]), mirrorRanks(piece_bb[WHITE_ROOK] | piece_bb[BLACK_ROOK]),
               mirrorRanks(piece_bb[WHITE_BISHOP] | piece_bb[BLACK_BISHOP]), mirrorRanks(piece_bb[WHITE_KNIGHT] | piece_bb[BLACK_KNIGHT]),
               mirrorRanks(piece_bb[WHITE_PAWN] | piece_bb[BLACK_PAWN]), fmr, ep_square == NO_SQUARE ? 0 : (ep_square ^ 56), stm == WHITE ? PYRRHIC_WHITE : PYRRHIC_BLACK,
               has_repeated, &results
           ) != 0;
}

void Board::makeMove(Move move) {
    Square from = From(move);
    Square to = To(move);

    if (c960 && Castle(move)) {
        to = castle_destination_to_actual(move, stm);
    }

    Piece piece = MovePiece(move);
    Piece captured = IsEP(move) ? makePiece(PAWN, xstm) : piece_board[to];

    acc_ply++;
    accumulator_stack[acc_ply].record(move, stm, captured, static_cast<uint8_t>(getLSB(piece_bb[WHITE_KING])), static_cast<uint8_t>(getLSB(piece_bb[BLACK_KING])));

    history[history_ply++] = BoardHistory(
        castling, ep_square, fmr, captured, checkers, legal_mask, threatened_by[WHITE], threatened_by[BLACK], pinned, zobrist_hash, pawn_hash, material_pst_score
    );

    fmr++;

    flipBits(piece_bb[piece], from, to);
    flipBits(occ[stm], from, to);
    flipBits(occ[BOTH], from, to);

    piece_board[from] = NO_PIECE;
    piece_board[to] = piece;

    Score pst_delta = pst[piece][to] - pst[piece][from];
    if (stm == WHITE) {
        material_pst_score += pst_delta;
    } else {
        material_pst_score -= pst_delta;
    }

    zobrist_hash ^= piece_keys[piece][from];

    if (Castle(move)) {
        switch (to) {
        // K
        case G1: {
            // move kingside rook
            popBit(piece_bb[WHITE_ROOK], ::castling.rstart[0]);
            setBit(piece_bb[WHITE_ROOK], F1);
            flipBit(occ[stm], ::castling.rstart[0]);
            flipBit(occ[BOTH], ::castling.rstart[0]);
            flipBit(occ[stm], F1);
            flipBit(occ[BOTH], F1);
            piece_board[::castling.rstart[0]] = NO_PIECE;
            piece_board[F1] = WHITE_ROOK;
            zobrist_hash ^= piece_keys[WHITE_ROOK][::castling.rstart[0]];
            zobrist_hash ^= piece_keys[WHITE_ROOK][F1];
            material_pst_score += pst[WHITE_ROOK][F1] - pst[WHITE_ROOK][::castling.rstart[0]];
            break;
        }
        // Q
        case C1: {
            // move queenside rook
            popBit(piece_bb[WHITE_ROOK], ::castling.rstart[1]);
            setBit(piece_bb[WHITE_ROOK], D1);
            flipBit(occ[stm], ::castling.rstart[1]);
            flipBit(occ[BOTH], ::castling.rstart[1]);
            flipBit(occ[stm], D1);
            flipBit(occ[BOTH], D1);
            piece_board[::castling.rstart[1]] = NO_PIECE;
            piece_board[D1] = WHITE_ROOK;
            zobrist_hash ^= piece_keys[WHITE_ROOK][::castling.rstart[1]];
            zobrist_hash ^= piece_keys[WHITE_ROOK][D1];
            material_pst_score += pst[WHITE_ROOK][D1] - pst[WHITE_ROOK][::castling.rstart[1]];
            break;
        }
        // k
        case G8: {
            popBit(piece_bb[BLACK_ROOK], ::castling.rstart[2]);
            setBit(piece_bb[BLACK_ROOK], F8);
            flipBit(occ[stm], ::castling.rstart[2]);
            flipBit(occ[BOTH], ::castling.rstart[2]);
            flipBit(occ[stm], F8);
            flipBit(occ[BOTH], F8);
            piece_board[::castling.rstart[2]] = NO_PIECE;
            piece_board[F8] = BLACK_ROOK;
            zobrist_hash ^= piece_keys[BLACK_ROOK][::castling.rstart[2]];
            zobrist_hash ^= piece_keys[BLACK_ROOK][F8];
            material_pst_score -= pst[BLACK_ROOK][F8] - pst[BLACK_ROOK][::castling.rstart[2]];
            break;
        }
        // q
        case C8: {
            popBit(piece_bb[BLACK_ROOK], ::castling.rstart[3]);
            setBit(piece_bb[BLACK_ROOK], D8);
            flipBit(occ[stm], ::castling.rstart[3]);
            flipBit(occ[BOTH], ::castling.rstart[3]);
            flipBit(occ[stm], D8);
            flipBit(occ[BOTH], D8);
            piece_board[::castling.rstart[3]] = NO_PIECE;
            piece_board[D8] = BLACK_ROOK;
            zobrist_hash ^= piece_keys[BLACK_ROOK][::castling.rstart[3]];
            zobrist_hash ^= piece_keys[BLACK_ROOK][D8];
            material_pst_score -= pst[BLACK_ROOK][D8] - pst[BLACK_ROOK][::castling.rstart[3]];
            break;
        }
        default: // should never get here, removing warning
            break;
        }
    } else if (Capture(move)) {
        Square sq = IsEP(move) ? static_cast<Square>(static_cast<int>(to) - (stm == WHITE ? NORTH : SOUTH)) : to;

        if (IsEP(move)) {
            piece_board[sq] = NO_PIECE;
        }

        flipBit(piece_bb[captured], sq);
        flipBit(occ[xstm], sq);
        flipBit(occ[BOTH], sq);

        zobrist_hash ^= piece_keys[captured][sq];
        phase_score -= phase_weights[makeDefaultPiece(captured)];

        Score captured_val = material_values[makeDefaultPiece(captured)] + pst[captured][sq];
        if (stm == WHITE) {
            material_pst_score += captured_val; // removing black piece adds to score
        } else {
            material_pst_score -= captured_val; // removing white piece subtracts from score
        }

        if (captured == makePiece(PAWN, xstm)) {
            pawn_hash ^= piece_keys[makePiece(PAWN, xstm)][sq]; // Remove captured pawn
        }

        fmr = 0;
    }

    if (ep_square != NO_SQUARE) {
        zobrist_hash ^= ep_keys[ep_square];
        ep_square = NO_SQUARE;
    }

    if (castling) {
        zobrist_hash ^= castle_keys[castling];
        castling &= castling_rights[from];
        castling &= castling_rights[to];
        zobrist_hash ^= castle_keys[castling];
    }

    // Special pawn rules
    if (piece == makePiece(PAWN, stm)) {
        // Update STM pawn hash
        pawn_hash ^= piece_keys[piece][from] ^ piece_keys[piece][to];
        // Establish EP square if necessary
        if ((from ^ to) == 16) {
            Square new_ep_square = static_cast<Square>(to - (stm == WHITE ? NORTH : SOUTH));

            if (getPawnAttacks(new_ep_square, stm) & piece_bb[makePiece(PAWN, xstm)]) {
                ep_square = new_ep_square;
                zobrist_hash ^= ep_keys[new_ep_square];
            }
        } else if (Prom(move)) { // Promotion
            Piece prom_piece = makePiece(promPiece(move), stm);

            flipBit(piece_bb[piece], to);
            flipBit(piece_bb[prom_piece], to);

            piece_board[to] = static_cast<Piece>(prom_piece);
            zobrist_hash ^= piece_keys[prom_piece][to] ^ piece_keys[piece][to];
            phase_score += phase_weights[makeDefaultPiece(prom_piece)];

            Score prom_delta = (material_values[makeDefaultPiece(prom_piece)] + pst[prom_piece][to]) - (material_values[PAWN] + pst[piece][to]);
            if (stm == WHITE) {
                material_pst_score += prom_delta;
            } else {
                material_pst_score -= prom_delta;
            }

            pawn_hash ^= piece_keys[piece][to]; // Undo to hash- pawn no longer exists
        }

        fmr = 0;
    }

    zobrist_hash ^= piece_keys[piece][to];
    zobrist_hash ^= side_key;
    move_number += (stm == BLACK);
    std::swap(stm, xstm);

    setSpecials();

    if (makeDefaultPiece(piece) == KING) {
        accumulator_stack[acc_ply].refreshIfKingCrossed(*this, from, to);
    }

    assert(piece_bb[WHITE_KING] != 0ULL);
    assert(piece_bb[BLACK_KING] != 0ULL);
}

void Board::undoMove(Move move) {
    Square from = From(move);
    Square to = To(move);
    Piece piece = MovePiece(move);

    if (c960 && Castle(move)) {
        to = castle_destination_to_actual(move, stm);
    }

    history_ply--;
    BoardHistory& hist_data = history[history_ply];
    castling = hist_data.castling;
    ep_square = hist_data.ep_square;
    fmr = hist_data.fmr;
    checkers = hist_data.checkers;
    legal_mask = hist_data.legal_mask;
    threatened_by[WHITE] = hist_data.threatened_by[WHITE];
    threatened_by[BLACK] = hist_data.threatened_by[BLACK];
    pinned = hist_data.pinned;
    zobrist_hash = hist_data.zobrist_hash;
    pawn_hash = hist_data.pawn_hash;
    material_pst_score = hist_data.material_pst_score;
    acc_ply--;

    std::swap(stm, xstm);
    move_number -= (stm == BLACK);

    if (Prom(move)) {
        Piece prom_piece = makePiece(promPiece(move), stm);

        flipBit(piece_bb[piece], to);
        flipBit(piece_bb[prom_piece], to);

        piece_board[to] = piece;
        phase_score -= phase_weights[makeDefaultPiece(prom_piece)];
    }

    flipBits(piece_bb[piece], to, from);
    flipBits(occ[stm], to, from);
    flipBits(occ[BOTH], to, from);

    piece_board[from] = piece;
    piece_board[to] = NO_PIECE;

    if (Castle(move)) {
        switch (to) {
        // White Kingside (K) - Rook was on F1, move back to original square
        case G1:
            popBit(piece_bb[WHITE_ROOK], F1);
            setBit(piece_bb[WHITE_ROOK], ::castling.rstart[0]);
            flipBit(occ[stm], F1);
            flipBit(occ[BOTH], F1);
            flipBit(occ[stm], ::castling.rstart[0]);
            flipBit(occ[BOTH], ::castling.rstart[0]);
            piece_board[F1] = NO_PIECE;
            piece_board[::castling.rstart[0]] = WHITE_ROOK;
            break;

        // White Queenside (Q) - Rook was on D1, move back to original square
        case C1:
            popBit(piece_bb[WHITE_ROOK], D1);
            setBit(piece_bb[WHITE_ROOK], ::castling.rstart[1]);
            flipBit(occ[stm], D1);
            flipBit(occ[BOTH], D1);
            flipBit(occ[stm], ::castling.rstart[1]);
            flipBit(occ[BOTH], ::castling.rstart[1]);
            piece_board[D1] = NO_PIECE;
            piece_board[::castling.rstart[1]] = WHITE_ROOK;
            break;

        // Black Kingside (k) - Rook was on F8, move back to original square
        case G8:
            popBit(piece_bb[BLACK_ROOK], F8);
            setBit(piece_bb[BLACK_ROOK], ::castling.rstart[2]);
            flipBit(occ[stm], F8);
            flipBit(occ[BOTH], F8);
            flipBit(occ[stm], ::castling.rstart[2]);
            flipBit(occ[BOTH], ::castling.rstart[2]);
            piece_board[F8] = NO_PIECE;
            piece_board[::castling.rstart[2]] = BLACK_ROOK;
            break;

        // Black Queenside (q) - Rook was on D8, move back to original square
        case C8:
            popBit(piece_bb[BLACK_ROOK], D8);
            setBit(piece_bb[BLACK_ROOK], ::castling.rstart[3]);
            flipBit(occ[stm], D8);
            flipBit(occ[BOTH], D8);
            flipBit(occ[stm], ::castling.rstart[3]);
            flipBit(occ[BOTH], ::castling.rstart[3]);
            piece_board[D8] = NO_PIECE;
            piece_board[::castling.rstart[3]] = BLACK_ROOK;
            break;
        default: // should never get here
            break;
        }
    } else if (Capture(move)) {
        Square sq = IsEP(move) ? static_cast<Square>(static_cast<int>(to) - (stm == WHITE ? NORTH : SOUTH)) : to;
        Piece captured = hist_data.captured_piece;

        flipBit(piece_bb[captured], sq);
        flipBit(occ[xstm], sq);
        flipBit(occ[BOTH], sq);

        piece_board[sq] = captured;
        phase_score += phase_weights[makeDefaultPiece(captured)];
    }
}

void Board::makeNullMove() {
    acc_ply++;
    accumulator_stack[acc_ply].record(NO_MOVE, stm, NO_PIECE, static_cast<uint8_t>(getLSB(piece_bb[WHITE_KING])), static_cast<uint8_t>(getLSB(piece_bb[BLACK_KING])));

    history[history_ply++] = BoardHistory(
        castling, ep_square, fmr, NO_PIECE, checkers, legal_mask, threatened_by[WHITE], threatened_by[BLACK], pinned, zobrist_hash, pawn_hash, material_pst_score
    );
    if (ep_square != NO_SQUARE) {
        zobrist_hash ^= ep_keys[ep_square];
        ep_square = NO_SQUARE;
    }
    std::swap(stm, xstm);
    zobrist_hash ^= side_key;
    setSpecials();
}

void Board::undoNullMove() {
    history_ply--;
    const BoardHistory& hist_data = history[history_ply];
    castling = hist_data.castling;
    ep_square = hist_data.ep_square;
    fmr = hist_data.fmr;
    checkers = hist_data.checkers;
    legal_mask = hist_data.legal_mask;
    threatened_by[WHITE] = hist_data.threatened_by[WHITE];
    threatened_by[BLACK] = hist_data.threatened_by[BLACK];
    pinned = hist_data.pinned;
    zobrist_hash = hist_data.zobrist_hash;
    pawn_hash = hist_data.pawn_hash;
    material_pst_score = hist_data.material_pst_score;
    acc_ply--;
    std::swap(stm, xstm);
}

void Board::refreshZobrist() {
    zobrist_hash = 0ULL;
    pawn_hash = 0ULL;
    BitBoard bb;

    for (uint8_t pc = static_cast<uint8_t>(WHITE_PAWN); pc <= static_cast<uint8_t>(BLACK_KING); pc++) {
        bb = piece_bb[pc];
        while (bb) // This can in theory be a for loop. Maybe it looks nicer, maybe it doesn't?
        {
            uint8_t sq = popLSB(bb);
            zobrist_hash ^= piece_keys[pc][sq];
            if (makeDefaultPiece(static_cast<Piece>(pc)) == PAWN) {
                pawn_hash ^= piece_keys[pc][sq];
            }
        }
    }

    if (ep_square != NO_SQUARE) {
        zobrist_hash ^= ep_keys[ep_square];
    }

    zobrist_hash ^= castle_keys[castling];

    if (stm == BLACK) {
        zobrist_hash ^= side_key;
    }
}

void Board::setSpecials() {
    Square king_square = static_cast<Square>(getLSB(piece_bb[makePiece(KING, stm)]));

    pinned = BitBoard(0);
    checkers = (getKnightAttacks(king_square) & piece_bb[makePiece(KNIGHT, xstm)]);
    checkers |= (getPawnAttacks(king_square, stm) & piece_bb[makePiece(PAWN, xstm)]);

    BitBoard sliders = (piece_bb[makePiece(BISHOP, xstm)] | piece_bb[makePiece(QUEEN, xstm)]) & getBishopAttacks(king_square, BitBoard(0));
    sliders |= (piece_bb[makePiece(ROOK, xstm)] | piece_bb[makePiece(QUEEN, xstm)]) & getRookAttacks(king_square, BitBoard(0));

    while (sliders) {
        Square sq = static_cast<Square>(popLSB(sliders));
        BitBoard blockers = between_squares[king_square][sq] & occ[BOTH];

        if (!blockers) {
            setBit(checkers, sq);
        } else if (!multipleActiveBits(blockers)) {
            pinned |= blockers & occ[stm];
        }
    }
    if (checkers == 0) {
        legal_mask = ~BitBoard(0);
    } else { // num checkers == 1 only can be changed later if needed
        Square checker_sq = static_cast<Square>(getLSB(checkers));
        legal_mask = checkers;
        Piece checker_piece = pieceAt(static_cast<uint8_t>(checker_sq));
        DefaultPiece checker_type = makeDefaultPiece(checker_piece);
        if (checker_type == BISHOP || checker_type == ROOK || checker_type == QUEEN) {
            legal_mask |= between_squares[king_square][checker_sq];
        }
    }
    setThreatened();
}

void Board::setPhase() {
    phase_score = 0;
    phase_score += phase_weights[PAWN] * bitCount(piece_bb[WHITE_PAWN] | piece_bb[BLACK_PAWN]);
    phase_score += phase_weights[KNIGHT] * bitCount(piece_bb[WHITE_KNIGHT] | piece_bb[BLACK_KNIGHT]);
    phase_score += phase_weights[BISHOP] * bitCount(piece_bb[WHITE_BISHOP] | piece_bb[BLACK_BISHOP]);
    phase_score += phase_weights[ROOK] * bitCount(piece_bb[WHITE_ROOK] | piece_bb[BLACK_ROOK]);
    phase_score += phase_weights[QUEEN] * bitCount(piece_bb[WHITE_QUEEN] | piece_bb[BLACK_QUEEN]);
}

void Board::refreshMaterialPST() {
    material_pst_score = Score();
    for (uint8_t pc = WHITE_PAWN; pc <= BLACK_KING; pc++) {
        BitBoard bb = piece_bb[pc];
        Score piece_mat = material_values[makeDefaultPiece(static_cast<Piece>(pc))];
        bool is_white = (pc <= WHITE_KING);
        while (bb) {
            uint8_t sq = popLSB(bb);
            Score val = piece_mat + pst[pc][sq];
            if (is_white) {
                material_pst_score += val;
            } else {
                material_pst_score -= val;
            }
        }
    }
}

void Board::setThreatened() {
    threatened_by[WHITE] = shiftPawnAttacks(piece_bb[WHITE_PAWN], WHITE);
    threatened_by[BLACK] = shiftPawnAttacks(piece_bb[BLACK_PAWN], BLACK);

    for (int white_index = WHITE_PAWN + 1, black_index = BLACK_PAWN + 1; white_index <= WHITE_KING; white_index++, black_index++) {
        BitBoard cur_piece_bb = piece_bb[white_index];
        while (cur_piece_bb) {
            Square cur_square = static_cast<Square>(popLSB(cur_piece_bb));
            threatened_by[WHITE] |= getPieceAttacks(static_cast<Piece>(white_index), cur_square, occ[BOTH]);
        }

        cur_piece_bb = piece_bb[black_index];
        while (cur_piece_bb) {
            Square cur_square = static_cast<Square>(popLSB(cur_piece_bb));
            threatened_by[BLACK] |= getPieceAttacks(static_cast<Piece>(black_index), cur_square, occ[BOTH]);
        }
    }
}
