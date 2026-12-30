#ifndef HOSTCALL_H
#define HOSTCALL_H

struct HostInterface;

void HostCall_Init(struct HostInterface *iface);
void *HostCall_Wrap(const char *symbol, void *ptr);

#endif
