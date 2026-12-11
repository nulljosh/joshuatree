/* Joshua Tree shim for musl's internal features.h (its src/include one): only what the vendored maths uses. */
#ifndef FEATURES_H
#define FEATURES_H
#define weak_alias(old, new) extern __typeof(old) new __attribute__((__weak__, __alias__(#old)))
#endif
