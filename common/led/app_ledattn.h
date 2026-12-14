#ifndef appled_attn_h_
#define appled_attn_h_

#include <stdbool.h>

#ifndef ATTN_LED_PIN
#define ATTN_LED_PIN 19
#endif

void appled_init(void);
void appled_set(bool);

#endif