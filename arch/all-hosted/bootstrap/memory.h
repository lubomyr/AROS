void *AllocateRO(size_t len);
void *AllocateRW(size_t len);
void *AllocateRAM32(size_t len);
/* Hosts which have to look for low memory: the largest size up to len it has room for, or len */
size_t FindRAM32(size_t len, size_t minimum);
void *AllocateRAM(size_t len);
int SetRO(void *addr, size_t len);
