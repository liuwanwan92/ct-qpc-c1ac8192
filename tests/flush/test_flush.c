//============================================================================
// Test suite for QActive_flushEQueue()
//============================================================================
#include "qp_port.h"
#include "qsafe.h"
#include "qs_dummy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Access internal registry for test cleanup
extern QActive * QActive_registry_[];

//----------------------------------------------------------------------------
// Test signals
enum TestSignals {
    SIG_A = Q_USER_SIG, // 4
    SIG_B,              // 5
    SIG_C,              // 6
    SIG_D,              // 7
    SIG_E,              // 8
    SIG_F,              // 9
    SIG_G,              // 10
    MAX_SIG
};

//----------------------------------------------------------------------------
// Test Active Object
typedef struct {
    QActive super;
} TestAO;

static QState TestAO_initial(void *me, QEvt const *e);
static QState TestAO_idle(void *me, QEvt const *e);

static void TestAO_ctor(TestAO *me) {
    QActive_ctor(&me->super, Q_STATE_CAST(&TestAO_initial));
}

static QState TestAO_initial(void *me, QEvt const *e) {
    (void)e;
    return Q_TRAN(&TestAO_idle);
}

static QState TestAO_idle(void *me, QEvt const *e) {
    (void)me;
    switch (e->sig) {
        case Q_ENTRY_SIG:
            return Q_HANDLED();
        default:
            return Q_SUPER(&QHsm_top);
    }
}

//----------------------------------------------------------------------------
// Framework callbacks
Q_NORETURN Q_onError(char const * const module, int_t const id) {
    fprintf(stderr, "ASSERTION FAILED: module=%s id=%d\n", module, id);
    exit(1);
}
void QF_onStartup(void) {}
void QF_onCleanup(void) {}
void QV_onIdle(void) {}

//----------------------------------------------------------------------------
// Test infrastructure
static int tests_run    = 0;
static int tests_passed = 0;

#define TEST_ASSERT(cond_) do {                                       \
    if (!(cond_)) {                                                   \
        fprintf(stderr, "  FAIL: %s (line %d)\n", #cond_, __LINE__); \
        return 0;                                                     \
    }                                                                 \
} while (0)

#define RUN_TEST(fn_) do {                               \
    ++tests_run;                                         \
    printf("  %-50s ", #fn_);                            \
    if (fn_()) { ++tests_passed; printf("PASS\n"); }    \
    else       { printf("FAIL\n"); }                     \
} while (0)

//----------------------------------------------------------------------------
// Shared storage
static TestAO       l_testAO;
static QEvtPtr      l_qSto[16]; // queue storage (capacity = 16 ring + 1 front = 17)
static QSubscrList  l_subscrSto[MAX_SIG];

// Pool for dynamic events
typedef union {
    QEvt    e;
    void   *p;
    double  d;
} PoolBlock;
static PoolBlock l_poolSto[32];

//----------------------------------------------------------------------------
// Helper: reset the AO and its queue for a fresh test
static void setup(void) {
    // Clean up from any previous test
    uint_fast8_t prevPrio = l_testAO.super.prio;
    if (prevPrio != 0U) {
        QActive_registry_[prevPrio] = (QActive *)0;
        QPSet_remove(&QV_priv_.readySet, prevPrio);
    }

    // Zero out AO and queue storage
    memset(&l_testAO, 0, sizeof(l_testAO));
    memset(l_qSto, 0, sizeof(l_qSto));

    // Reconstruct and start the AO
    TestAO_ctor(&l_testAO);
    QActive_start(&l_testAO.super,
        Q_PRIO(1U, 0U),   // prio=1, pthre=0
        l_qSto, Q_DIM(l_qSto),
        (void *)0, 0U,    // no stack (QV)
        (void *)0);       // no init parameter

    // After start, queue is empty and AO is NOT in readySet
    // (no events posted yet)
}

// Helper: directly post a static event with a given signal
static QEvt const *post_static(QSignal sig) {
    static QEvt evts[16]; // reusable static events
    static uint_fast8_t idx = 0U;
    QEvt *e = &evts[idx % Q_DIM(evts)];
    QEvt_ctor(e, (enum_t)sig);
    QACTIVE_POST(&l_testAO.super, e, &l_testAO.super);
    ++idx;
    return e;
}

// Helper: post a dynamic event with a given signal
static void post_dynamic(QSignal sig) {
    QEvt *e = Q_NEW(QEvt, sig);
    QACTIVE_POST(&l_testAO.super, e, &l_testAO.super);
}

//============================================================================
// TEST CASES
//============================================================================

//............................................................................
// 1. Flush on an empty queue returns 0, no side effects
static int test_empty_queue(void) {
    setup();

    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_G);
    TEST_ASSERT(n == 0U);
    TEST_ASSERT(l_testAO.super.eQueue.frontEvt.e == (QEvt *)0);
    TEST_ASSERT(l_testAO.super.eQueue.nFree
                == (QEQueueCtr)(Q_DIM(l_qSto) + 1U));
    return 1;
}

//............................................................................
// 2. Dynamic events are returned to the pool after flush
static int test_dynamic_event_gc(void) {
    setup();

    uint16_t freeBefore = QF_getPoolFree(1U);

    // Post 3 dynamic events
    post_dynamic(SIG_A);
    post_dynamic(SIG_B);
    post_dynamic(SIG_C);

    uint16_t freeAfterPost = QF_getPoolFree(1U);
    TEST_ASSERT(freeAfterPost == freeBefore - 3U);

    // Flush all 3
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_C);
    TEST_ASSERT(n == 3U);

    // Pool blocks must be returned
    uint16_t freeAfterFlush = QF_getPoolFree(1U);
    TEST_ASSERT(freeAfterFlush == freeBefore);

    // Queue must be empty
    TEST_ASSERT(l_testAO.super.eQueue.frontEvt.e == (QEvt *)0);
    return 1;
}

//............................................................................
// 3. Static (immutable) events are not recycled to the pool
static int test_static_event_safe(void) {
    setup();

    uint16_t freeBefore = QF_getPoolFree(1U);

    // Post static events
    post_static(SIG_A);
    post_static(SIG_B);

    // Pool count must not change (static events don't come from pool)
    TEST_ASSERT(QF_getPoolFree(1U) == freeBefore);

    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_B);
    TEST_ASSERT(n == 2U);

    // Pool count still unchanged
    TEST_ASSERT(QF_getPoolFree(1U) == freeBefore);

    // Queue must be empty
    TEST_ASSERT(l_testAO.super.eQueue.frontEvt.e == (QEvt *)0);
    return 1;
}

//............................................................................
// 4. Signal range: only matching signals are flushed, order preserved
static int test_signal_range_filter(void) {
    setup();

    // Post events: SIG_A(4), SIG_B(5), SIG_C(6), SIG_D(7), SIG_E(8)
    post_static(SIG_A);
    post_static(SIG_B);
    post_static(SIG_C);
    post_static(SIG_D);
    post_static(SIG_E);

    // Flush only [SIG_C .. SIG_D] = signals 6,7
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_C, SIG_D);
    TEST_ASSERT(n == 2U);

    // 3 events should remain: SIG_A, SIG_B, SIG_E in FIFO order
    QEQueue *eq = &l_testAO.super.eQueue;
    QEQueueCtr capacity = (QEQueueCtr)(Q_DIM(l_qSto) + 1U);
    QEQueueCtr nFree = eq->nFree;
    QEQueueCtr nRemaining = capacity - nFree;
    TEST_ASSERT(nRemaining == 3U);

    // Verify FIFO order by extracting events
    // frontEvt should be SIG_A
    TEST_ASSERT(eq->frontEvt.e != (QEvt *)0);
    TEST_ASSERT((QSignal)eq->frontEvt.e->sig == SIG_A);

    // Get all events to verify order
    QEvt const *e1 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e1->sig == SIG_A);

    QEvt const *e2 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e2->sig == SIG_B);

    QEvt const *e3 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e3->sig == SIG_E);

    // Queue now empty
    TEST_ASSERT(eq->frontEvt.e == (QEvt *)0);
    return 1;
}

//............................................................................
// 5. Flush with no matches returns 0, queue unchanged
static int test_no_match(void) {
    setup();

    post_static(SIG_A);
    post_static(SIG_B);
    post_static(SIG_C);

    QEQueue *eq = &l_testAO.super.eQueue;
    QEQueueCtr nFreeBefore = eq->nFree;

    // Flush a range that doesn't match any posted signal
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_F, SIG_G);
    TEST_ASSERT(n == 0U);
    TEST_ASSERT(eq->nFree == nFreeBefore);
    TEST_ASSERT(eq->frontEvt.e != (QEvt *)0);

    // Verify all 3 events still present in correct order
    QEvt const *e1 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e1->sig == SIG_A);

    QEvt const *e2 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e2->sig == SIG_B);

    QEvt const *e3 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e3->sig == SIG_C);
    return 1;
}

//............................................................................
// 6. Full flush removes AO from readySet
static int test_readyset_cleared(void) {
    setup();

    post_static(SIG_A);
    post_static(SIG_B);

    // AO should be in the readySet now
    TEST_ASSERT(QPSet_hasElement(&QV_priv_.readySet,
                                (uint_fast8_t)l_testAO.super.prio));

    // Flush everything
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_B);
    TEST_ASSERT(n == 2U);

    // readySet must no longer contain this AO
    TEST_ASSERT(!QPSet_hasElement(&QV_priv_.readySet,
                                 (uint_fast8_t)l_testAO.super.prio));

    // Queue must be empty
    TEST_ASSERT(l_testAO.super.eQueue.frontEvt.e == (QEvt *)0);
    return 1;
}

//............................................................................
// 7. Partial flush leaves AO in readySet
static int test_readyset_kept(void) {
    setup();

    post_static(SIG_A);
    post_static(SIG_B);

    TEST_ASSERT(QPSet_hasElement(&QV_priv_.readySet,
                                (uint_fast8_t)l_testAO.super.prio));

    // Flush only SIG_A, SIG_B remains
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_A);
    TEST_ASSERT(n == 1U);

    // readySet must still contain this AO (queue not empty)
    TEST_ASSERT(QPSet_hasElement(&QV_priv_.readySet,
                                (uint_fast8_t)l_testAO.super.prio));

    QEvt const *e = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e->sig == SIG_B);
    return 1;
}

//............................................................................
// 8. Deferred queue is NOT affected by flush
static int test_deferred_isolation(void) {
    setup();

    // Set up a separate deferred queue
    static QEvtPtr deferSto[8];
    QEQueue deferQ;
    QEQueue_init(&deferQ, deferSto, Q_DIM(deferSto));

    // Post events to main queue
    post_static(SIG_A);
    post_static(SIG_B);

    // Defer an event to the deferred queue
    static QEvt const deferEvt = QEVT_INITIALIZER(SIG_C);
    QActive_defer(&l_testAO.super, &deferQ, &deferEvt);

    // Verify deferred queue has 1 event
    TEST_ASSERT(!QEQueue_isEmpty(&deferQ));

    // Flush main queue for ALL signals (including SIG_C)
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_G);
    TEST_ASSERT(n == 2U);

    // Deferred queue must still have its event untouched
    TEST_ASSERT(!QEQueue_isEmpty(&deferQ));
    QEvt const *de = QEQueue_get(&deferQ, l_testAO.super.prio);
    TEST_ASSERT(de != (QEvt *)0);
    TEST_ASSERT((QSignal)de->sig == SIG_C);

    return 1;
}

//............................................................................
// 9. Post after flush works correctly (queue consistency)
static int test_post_after_flush(void) {
    setup();

    post_static(SIG_A);
    post_static(SIG_B);
    post_static(SIG_C);

    // Flush all
    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_C);
    TEST_ASSERT(n == 3U);
    TEST_ASSERT(l_testAO.super.eQueue.frontEvt.e == (QEvt *)0);

    // Post new events after flush
    post_static(SIG_D);
    post_static(SIG_E);

    QEvt const *e1 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e1->sig == SIG_D);

    QEvt const *e2 = QActive_get_(&l_testAO.super);
    TEST_ASSERT((QSignal)e2->sig == SIG_E);

    TEST_ASSERT(l_testAO.super.eQueue.frontEvt.e == (QEvt *)0);
    return 1;
}

//............................................................................
// 10. Flush single frontEvt-only queue
static int test_single_event(void) {
    setup();

    post_static(SIG_A);

    // Only frontEvt, no ring events
    QEQueue *eq = &l_testAO.super.eQueue;
    QEQueueCtr capacity = (QEQueueCtr)(Q_DIM(l_qSto) + 1U);
    TEST_ASSERT(eq->nFree == capacity - 1U);

    uint_fast16_t n = QActive_flushEQueue(&l_testAO.super,
                                          SIG_A, SIG_A);
    TEST_ASSERT(n == 1U);
    TEST_ASSERT(eq->frontEvt.e == (QEvt *)0);
    TEST_ASSERT(eq->nFree == capacity);
    return 1;
}

//============================================================================
// main
//============================================================================
int main(void) {
    printf("=== QActive_flushEQueue test suite ===\n");

    // Initialize the framework
    QF_init();
    QActive_psInit(l_subscrSto, MAX_SIG);
    QF_poolInit(l_poolSto, sizeof(l_poolSto), sizeof(QEvt));

    // Run tests
    RUN_TEST(test_empty_queue);
    RUN_TEST(test_dynamic_event_gc);
    RUN_TEST(test_static_event_safe);
    RUN_TEST(test_signal_range_filter);
    RUN_TEST(test_no_match);
    RUN_TEST(test_readyset_cleared);
    RUN_TEST(test_readyset_kept);
    RUN_TEST(test_deferred_isolation);
    RUN_TEST(test_post_after_flush);
    RUN_TEST(test_single_event);

    printf("\nResults: %d/%d passed\n", tests_passed, tests_run);
    return (tests_passed == tests_run) ? 0 : 1;
}
