#include "median.h"

float median_f(float *v, uint8_t n)
{
    // Insertion sort: simple and fast enough for 5 values.
    for (uint8_t i = 1; i < n; i++) {
        float key = v[i];
        int8_t j = (int8_t)(i - 1);
        while (j >= 0 && v[j] > key) {   // shift bigger values one place right
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = key;
    }
    return v[n / 2];                      // middle element of the sorted list
}
