// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Sven Lübke
#include "ZipReader.h"
#include "ZipWriter.h"
#include <QCoreApplication>
#include <QFile>

namespace {
/// A little-endian 16-bit value at `at` of `d` (0 past the end).
quint16 get16(const QByteArray& d, qsizetype at)
{
    if (at < 0 || at + 2 > d.size()) return 0;
    return quint16(uchar(d[at]) | (uchar(d[at + 1]) << 8));
}

/// A little-endian 32-bit value at `at` of `d` (0 past the end).
quint32 get32(const QByteArray& d, qsizetype at) { return quint32(get16(d, at)) | (quint32(get16(d, at + 2)) << 16); }

// Raw DEFLATE (RFC 1951): stored, fixed and dynamic Huffman blocks.
struct Inflater {
    const uchar* in = nullptr;
    qsizetype inLen = 0, inPos = 0;
    quint32 bitBuf = 0;
    int bitCnt = 0;
    bool bad = false;
    QByteArray out;

    struct Huffman { short count[16]; short symbol[320]; };

    /// The next `need` bits (0..16), lowest first; sets `bad` at the end of the input.
    int bits(int need)
    {
        quint32 val = bitBuf;
        while (bitCnt < need) {
            if (inPos >= inLen) { bad = true; return 0; }
            val |= quint32(in[inPos++]) << bitCnt;
            bitCnt += 8;
        }
        bitBuf = need >= 32 ? 0 : val >> need;
        bitCnt -= need;
        return int(val & ((1u << need) - 1));
    }

    /// The canonical code of the code `lengths` of `n` symbols; false when they over-subscribe it.
    static bool build(Huffman& h, const short* lengths, int n)
    {
        for (short& c : h.count) c = 0;
        for (int s = 0; s < n; ++s) h.count[lengths[s]]++;
        if (h.count[0] == n) return true;   // no codes at all
        int left = 1;
        for (int len = 1; len < 16; ++len) {
            left = (left << 1) - h.count[len];
            if (left < 0) return false;
        }
        short offs[16];
        offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = short(offs[len] + h.count[len]);
        for (int s = 0; s < n; ++s)
            if (lengths[s]) h.symbol[offs[lengths[s]]++] = short(s);
        return true;
    }

    /// The next symbol of code `h`; -1 (and `bad`) for a code that is not there.
    int decode(const Huffman& h)
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; ++len) {
            code |= bits(1);
            if (bad) return -1;
            const int count = h.count[len];
            if (code - count < first) return h.symbol[index + (code - first)];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        bad = true;
        return -1;
    }

    /// The literals and copies of one Huffman block, up to its end symbol.
    bool codes(const Huffman& lit, const Huffman& dist)
    {
        static const short lbase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                        67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int dbase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                      1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int sym = decode(lit);
            if (bad || sym < 0) return false;
            if (sym < 256) { out.append(char(sym)); continue; }
            if (sym == 256) return true;
            sym -= 257;
            if (sym >= 29) return false;
            const int len = lbase[sym] + bits(lext[sym]);
            const int ds = decode(dist);
            if (bad || ds < 0 || ds >= 30) return false;
            const int back = dbase[ds] + bits(dext[ds]);
            if (bad || back > out.size()) return false;
            const qsizetype from = out.size() - back;
            for (int i = 0; i < len; ++i) out.append(out.at(from + i));   // copies may overlap what they add
        }
    }

    /// A block stored as it is.
    bool stored()
    {
        bitBuf = 0;   // to the next whole byte
        bitCnt = 0;
        if (inPos + 4 > inLen) return false;
        const int len = in[inPos] | (in[inPos + 1] << 8);
        const int nlen = in[inPos + 2] | (in[inPos + 3] << 8);
        inPos += 4;
        if (len != (~nlen & 0xffff) || inPos + len > inLen) return false;
        out.append(reinterpret_cast<const char*>(in + inPos), len);
        inPos += len;
        return true;
    }

    /// A block with the fixed codes of RFC 1951.
    bool fixed()
    {
        static Huffman lit, dist;
        static const bool made = [] {
            short l[288];
            for (int s = 0; s < 288; ++s) l[s] = s < 144 ? 8 : s < 256 ? 9 : s < 280 ? 7 : 8;
            build(lit, l, 288);
            for (int s = 0; s < 30; ++s) l[s] = 5;
            build(dist, l, 30);
            return true;
        }();
        Q_UNUSED(made);
        return codes(lit, dist);
    }

    /// A block that brings its own codes.
    bool dynamic()
    {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        const int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
        if (bad || nlen > 286 || ndist > 30) return false;
        short lengths[320] = {};
        for (int i = 0; i < ncode; ++i) lengths[order[i]] = short(bits(3));
        Huffman lencode, distcode;
        if (bad || !build(lencode, lengths, 19)) return false;
        int i = 0;
        while (i < nlen + ndist) {
            int sym = decode(lencode);
            if (bad || sym < 0) return false;
            if (sym < 16) { lengths[i++] = short(sym); continue; }
            short len = 0;
            if (sym == 16) {
                if (i == 0) return false;
                len = lengths[i - 1];
                sym = 3 + bits(2);
            } else if (sym == 17) {
                sym = 3 + bits(3);
            } else {
                sym = 11 + bits(7);
            }
            if (bad || i + sym > nlen + ndist) return false;
            while (sym--) lengths[i++] = len;
        }
        if (lengths[256] == 0) return false;   // no end of block
        return build(lencode, lengths, nlen) && build(distcode, lengths + nlen, ndist) && codes(lencode, distcode);
    }
};
} // namespace

/// Unpacks raw DEFLATE data (as a .zip stores it, without zlib's header); *ok false and "" for broken data.
/// Example: ZipReader::inflate(compressed, &ok)
QByteArray ZipReader::inflate(const QByteArray& raw, bool* ok)
{
    Inflater f;
    f.in = reinterpret_cast<const uchar*>(raw.constData());
    f.inLen = raw.size();
    bool good = true, last = false;
    while (good && !last) {
        last = f.bits(1);
        const int type = f.bits(2);
        if (f.bad) { good = false; break; }
        good = type == 0 ? f.stored() : type == 1 ? f.fixed() : type == 2 ? f.dynamic() : false;
    }
    if (ok) *ok = good && !f.bad;
    return good && !f.bad ? f.out : QByteArray();
}

/// Opens the .zip at `path` and reads its list of entries; isOpen() is false, with errorString(), for a file
/// that cannot be read or is no .zip. Example: ZipReader z(file); if (z.isOpen()) for (auto& n : z.names()) ...
ZipReader::ZipReader(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) { m_error = f.errorString(); return; }
    m_data = f.readAll();
    // the end record: in the last 64 KiB + 22 bytes (it may carry a comment)
    qsizetype end = -1;
    for (qsizetype at = m_data.size() - 22; at >= 0 && at >= m_data.size() - 22 - 65535; --at)
        if (get32(m_data, at) == 0x06054b50) { end = at; break; }
    const auto notZip = [this] { m_error = QCoreApplication::translate("ZipReader", "This is no .zip file, or it is damaged"); };
    if (end < 0) { notZip(); return; }
    const int count = get16(m_data, end + 10);
    qsizetype at = get32(m_data, end + 16);
    for (int n = 0; n < count; ++n) {
        if (get32(m_data, at) != 0x02014b50) { notZip(); return; }
        Entry e;
        e.method = get16(m_data, at + 10);
        e.crc = get32(m_data, at + 16);
        e.csize = get32(m_data, at + 20);
        e.usize = get32(m_data, at + 24);
        const int nameLen = get16(m_data, at + 28), extraLen = get16(m_data, at + 30), commentLen = get16(m_data, at + 32);
        e.offset = get32(m_data, at + 42);
        const QString name = QString::fromUtf8(m_data.mid(at + 46, nameLen));
        if (!name.endsWith(u'/') && !m_entries.contains(name)) {   // folders are no files
            m_entries.insert(name, e);
            m_order << name;
        }
        at += 46 + nameLen + extraLen + commentLen;
    }
}

/// The content of entry `name`, unpacked and checked against its CRC; *ok false and "" when the entry is
/// not there, is packed in another way, or is damaged.
QByteArray ZipReader::read(const QString& name, bool* ok) const
{
    if (ok) *ok = false;
    const auto it = m_entries.constFind(name);
    if (it == m_entries.cend()) return {};
    const Entry& e = *it;
    if (get32(m_data, e.offset) != 0x04034b50) return {};
    const qsizetype start = qsizetype(e.offset) + 30 + get16(m_data, e.offset + 26) + get16(m_data, e.offset + 28);
    if (start + qsizetype(e.csize) > m_data.size()) return {};
    const QByteArray body = m_data.mid(start, e.csize);
    bool good = e.method == 0;
    QByteArray data = good ? body : QByteArray();
    if (e.method == 8) data = inflate(body, &good);
    if (!good || quint32(data.size()) != e.usize || ZipWriter::crc32(data) != e.crc) return {};
    if (ok) *ok = true;
    return data;
}
