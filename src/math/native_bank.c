#include "native_bank.h"

FcBankStep fc_bank_step(uint32_t history, uint32_t request) {
    /* Wrap before dividing by four. Fill the top two bits explicitly so
       negative fractional results round down on every host. */
    uint32_t weighted = 3u * history;
    uint32_t sum = weighted + request;
    uint32_t sign = 0u - (sum >> 31);
    uint32_t value = (sum >> 2) | (sign << 30);
    return (FcBankStep){value, weighted, (sum >> 1) & 1u};
}
