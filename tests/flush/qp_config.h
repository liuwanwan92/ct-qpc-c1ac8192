#ifndef QP_CONFIG_H_
#define QP_CONFIG_H_

#define QF_MAX_ACTIVE    8U
#define QF_MAX_EPOOL     1U
#define QF_MAX_TICK_RATE  1U
#define QF_EVENT_SIZ_SIZE   2U
#define QF_TIMEEVT_CTR_SIZE 4U
#define QF_EQUEUE_CTR_SIZE  1U
#define QF_MPOOL_CTR_SIZE   2U
#define QF_MPOOL_SIZ_SIZE   2U
#define QP_API_VERSION      0

// Enable the feature under test
#define QACTIVE_CAN_FLUSH

#endif // QP_CONFIG_H_
