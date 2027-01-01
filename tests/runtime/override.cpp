// Implements two imports of the synthetic program: they have to replace their stubs.
#include <stdint.h>

extern "C" {
extern uint64_t hle_host_table[4];
uint64_t hle_host_table[4] = {10, 20, 30, 40};
double hle_scale(double x, uint64_t n);
double hle_scale(double x, uint64_t n) { return x * n; }
}
