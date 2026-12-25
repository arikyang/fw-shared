#ifndef CMDLINE_H
#define CMDLINE_H
#include <stddef.h>
#include <stdint.h>

/* Line-input flags. */
#define CMDLINE_SKIP_NUL        0x01u  /* discard 0x00 bytes instead of storing them */
#define CMDLINE_STICKY_OVERFLOW 0x02u  /* once too long, discard the rest of the line and ignore
                                          backspace until its end. Without this flag, backspace
                                          can bring an overlong line back within the limit. */

/* Number-parsing flags. */
#define CMDLINE_NUM_HEX         0x04u  /* accept a 0x or 0X prefix followed by hex digits */
#define CMDLINE_NUM_SIGN        0x08u  /* accept one leading '+' or '-' */

typedef struct {
    char    *buf;        /* caller storage, at least cap bytes */
    size_t   cap;        /* longest accepted line, in characters */
    size_t   count;      /* characters typed in the current line */
    unsigned flags;
    uint8_t  overflow;   /* internal: set by CMDLINE_STICKY_OVERFLOW */
} cmdline_t;

typedef enum {
    CMDLINE_NONE,        /* nothing to act on yet */
    CMDLINE_LINE,        /* a complete, non-empty line; its length is returned */
    CMDLINE_TOOLONG      /* a complete line that exceeded cap */
} cmdline_event_t;

void cmdline_init(cmdline_t *c, char *buf, size_t cap, unsigned flags);

/* Feeds one received byte. On CMDLINE_LINE, buf[0..*len) holds the line; it stays valid until the next call. */
cmdline_event_t cmdline_put(cmdline_t *c, uint8_t ch, size_t *len);

/* Tokens are separated by spaces or tabs. Returns the number of tokens found, which may be more
 * than max; only the first max are stored. */
typedef struct {
    const char *p;
    size_t      n;
} cmdline_tok_t;

size_t cmdline_tokenize(const char *s, size_t n, cmdline_tok_t *t, size_t max);
int    cmdline_is_word(const cmdline_tok_t *t, const char *word);

/* Returns 0 and sets *mag (saturating at 0xFFFFFFFF) and *negative, or -1 on a format error. */
int cmdline_parse_num(const char *s, size_t n, unsigned flags, uint32_t *mag, int *negative);

#endif
