// SPDX-License-Identifier: MIT
// Takes the chunk headers out of an HTTP body with "Transfer-Encoding: chunked",
// in whatever pieces it arrives.
#ifndef CHUNKDECODER_H
#define CHUNKDECODER_H

#include <string>

class ChunkDecoder
{
public:
    ChunkDecoder() : m_state(Size), m_left(0), m_digits(0) {}
    bool done() const { return m_state == Done; }
    // Appends the content to *out; false if the data makes no sense.
    bool feed(const char *data, size_t len, std::string *out)
    {
        size_t i = 0;
        while (i < len && m_state != Done) {
            if (m_state == Data) {
                const size_t n = m_left < len - i ? size_t(m_left) : len - i;
                out->append(data + i, n);
                i += n;
                m_left -= n;
                if (m_left == 0)
                    m_state = DataEnd;
                continue;
            }
            const char c = data[i++];
            if (m_state == Size) {
                const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
                            : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
                if (d >= 0) {
                    if (++m_digits > 12)
                        return false;
                    m_left = m_left * 16 + (unsigned long long)d;
                } else if (m_digits == 0) {
                    return false;
                } else if (c == '\n') {
                    sizeRead();
                } else {
                    m_state = Extension;
                }
            } else if (m_state == Extension) {
                if (c == '\n')
                    sizeRead();
            } else if (m_state == DataEnd) {
                if (c == '\n') {
                    m_state = Size;
                    m_left = 0;
                    m_digits = 0;
                } else if (c != '\r') {
                    return false;
                }
            }
        }
        return true;
    }

private:
    enum State { Size, Extension, Data, DataEnd, Done };
    void sizeRead() { m_state = m_left ? Data : Done; } // what follows the last chunk does not matter
    State m_state;
    unsigned long long m_left;
    int m_digits;
};

#endif
