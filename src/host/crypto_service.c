#include "host_csm.h"
#include "lab_trace.h"

static const HostCryptoPrimitive primitives[] = {
    [HOST_CSM_HASH] = HOST_CRYPTO_SHA256,
    [HOST_CSM_RECORD_MAC] = HOST_CRYPTO_HMAC_SHA256,
    [HOST_CSM_WIRELESS_SEAL] = HOST_CRYPTO_AES_GCM_SEAL,
    [HOST_CSM_WIRELESS_OPEN] = HOST_CRYPTO_AES_GCM_OPEN,
    [HOST_CSM_ENTROPY] = HOST_CRYPTO_RANDOM
};

static bool job_id_valid(HostCsmJobId id)
{
    return (unsigned)id < sizeof(primitives) / sizeof(primitives[0]);
}

HostCryptoResult HostCryIf_ProcessJob(unsigned channel, const HostCryptoJob *job)
{
    if (channel != 0) {
        return HOST_CRYPTO_INVALID;
    }
    LAB_VALUE("crypto.channel", channel);
    return HostCrypto_ProcessJob(job);
}

HostCryptoResult HostCsm_ProcessJob(HostCsmJobId id, const HostCryptoJob *job)
{
    if (!job_id_valid(id) || job == NULL) {
        return HOST_CRYPTO_INVALID;
    }
    HostCryptoJob routed = *job;
    LAB_VALUE("crypto.job", id);
    routed.primitive = primitives[id];
    return HostCryIf_ProcessJob(0u, &routed);
}

bool HostCsm_Submit(HostCsmQueue *queue, HostCsmJobId id, const HostCryptoJob *job,
                    HostCsmCompletion completion, void *context)
{
    if (queue->pending || !job_id_valid(id) || job == NULL || completion == NULL) {
        return false;
    }
    *queue = (HostCsmQueue){.job = *job, .id = id, .completion = completion,
                            .context = context, .pending = true};
    return true;
}

void HostCsm_MainFunction(HostCsmQueue *queue)
{
    if (!queue->pending) {
        return;
    }
    HostCryptoResult result = HostCsm_ProcessJob(queue->id, &queue->job);
    HostCsmCompletion completion = queue->completion;
    void *context = queue->context;
    *queue = (HostCsmQueue){0};
    completion(context, result);
}
