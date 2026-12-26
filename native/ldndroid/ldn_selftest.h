/* On-device self-tests, one module per invocation: `ldndroid selftest [module]`.
 *
 * Each module is a self-contained check of one layer, so a module can be validated on the
 * phone without a console and without the others:
 *   crypto-ladder   key ladder, advertisement encode/decode, auth request/response
 *   appdata         FRLG room application data (Pia header + base-85 room record)
 *   pia-crypto      Pia datagram envelope, CRC32, zstd raw block + decoder
 * `all` runs every module. The same functions are the test binaries the build runs. */
#ifndef LDNDROID_LDN_SELFTEST_H
#define LDNDROID_LDN_SELFTEST_H

/* Each returns the number of failed checks. */
int ldn_test_keys(void);
int ldn_test_appdata(void);
int ldn_test_pia_crypto(void);
int ldn_test_pia_modules(void);
int ldn_test_pia_bridge(void);
/* decodes an advertisement captured from a real console (skipped without console keys) */
int ldn_test_advert_real(void);

typedef struct {
    const char *name;
    const char *description;
    int (*run)(void);
} ldn_selftest_module;

const ldn_selftest_module *ldn_selftest_modules(int *count);

/* Runs one module by name (or all when name is NULL / "all"). Returns the number of failed
 * checks, or -1 when the module name is unknown. Prints one line per module. */
int ldn_selftest_run(const char *name);

#endif
