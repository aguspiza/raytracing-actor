// Helper coverage: the mailbox ring buffer inside actor.c.
//   gcc -O2 test_mailbox.c -o test_mailbox -lpthread && ./test_mailbox

#include "actor.c"

static int fails;
#define CHECK(c, what) \
    do { \
        if (c) printf("ok   %s\n", what); \
        else { printf("FAIL %s\n", what); fails = 1; } \
    } while (0)

static Mailbox q;

static void *fill(void *arg) {
    (void)arg;
    for (uint32_t i = 0; i <= MAILBOX; i++) mb_put(&q, (Msg){1, 0, i, i}); // one more than fits
    return NULL;
}

int main(void) {
    mb_init(&q);

    // FIFO across the wrap-around of head and tail
    int in_order = 1;
    for (uint32_t i = 0; i < 3 * MAILBOX; i++) {
        mb_put(&q, (Msg){1, 0, i, i});
        if (mb_take(&q).arg != i) in_order = 0;
    }
    CHECK(in_order, "messages come out in the order they went in, past the wrap");

    // a send to a full mailbox waits until the receiver takes one
    pthread_t t;
    pthread_create(&t, NULL, fill, NULL);
    struct timespec ms = {0, 50 * 1000 * 1000};
    nanosleep(&ms, NULL);
    pthread_mutex_lock(&q.lock);
    unsigned queued = q.tail - q.head;
    pthread_mutex_unlock(&q.lock);
    CHECK(queued == MAILBOX, "a full mailbox holds MAILBOX messages and the sender waits");
    int all = 1;
    for (uint32_t i = 0; i <= MAILBOX; i++)
        if (mb_take(&q).arg != i) all = 0;
    pthread_join(t, NULL);
    CHECK(all, "the waiting sender's message arrives once there is room");
    return fails;
}
