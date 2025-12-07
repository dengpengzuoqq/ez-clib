#ifndef EZ_CUTIL_CUST_SIGN_H
#define EZ_CUTIL_CUST_SIGN_H

struct ez_signal {
    int signo;
    int flags;
    char* signame;
    void (*handler)(struct ez_signal* sig);
};

void cust_signal_init(void);

extern void signal_quit_handler(struct ez_signal* sig);

#endif  // EZ_CUTIL_CUST_SIGN_H
