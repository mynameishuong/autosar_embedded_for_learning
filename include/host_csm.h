#ifndef HOST_CSM_H
#define HOST_CSM_H

#include "host_crypto.h"

#include <stdbool.h>

typedef enum {
    HOST_CSM_HASH,
    HOST_CSM_RECORD_MAC,
    HOST_CSM_WIRELESS_SEAL,
    HOST_CSM_WIRELESS_OPEN,
    HOST_CSM_ENTROPY
} HostCsmJobId;

typedef void (*HostCsmCompletion)(void *context, HostCryptoResult result);

typedef struct {
    HostCryptoJob job;
    HostCsmJobId id;
    HostCsmCompletion completion;
    void *context;
    bool pending;
} HostCsmQueue;

HostCryptoResult HostCryIf_ProcessJob(unsigned channel, const HostCryptoJob *job);
/* Csm selects the primitive for id. The primitive field in job is ignored here. */
HostCryptoResult HostCsm_ProcessJob(HostCsmJobId id, const HostCryptoJob *job);
/* Zero-initialize the queue. Keep job buffers live until completion. */
bool HostCsm_Submit(HostCsmQueue *queue, HostCsmJobId id, const HostCryptoJob *job,
                    HostCsmCompletion completion, void *context);
void HostCsm_MainFunction(HostCsmQueue *queue);

#endif
