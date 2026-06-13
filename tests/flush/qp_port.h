#ifndef QP_PORT_H_
#define QP_PORT_H_

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "qp_config.h"

// no-return function specifier (TCC-compatible fallback)
#ifdef __TINYC__
    #define Q_NORETURN   void
    #define Q_ASSERT_STATIC(expr_) /* not supported by TCC */
#else
    #define Q_NORETURN   _Noreturn void
    #define Q_ASSERT_STATIC(expr_) _Static_assert((expr_), "QP static assert")
#endif

// QActive event queue type (native QEQueue for QV)
#define QACTIVE_EQUEUE_TYPE  QEQueue

// Minimal critical section for single-threaded host test (no-ops)
#define QF_CRIT_STAT
#define QF_CRIT_ENTRY()   ((void)0)
#define QF_CRIT_EXIT()    ((void)0)
#define QF_CRIT_EST()     ((void)0)
#define QF_INT_DISABLE()  ((void)0)
#define QF_INT_ENABLE()   ((void)0)

// include QP framework headers in the required order
#include "qequeue.h"
#include "qmpool.h"
#include "qp.h"
#include "qv.h"    // QV kernel (provides QACTIVE_EQUEUE_FLUSH_DONE_)

#endif // QP_PORT_H_
