#include "mps_ota_topic_adapter.h"

#include "mps_api.h"
#include "mps_ota_receiver.h"
#include "mps_topic.h"

#include <string.h>

static MPS_OtaTopicAdapterResult_t publish_status(void)
{
  MPS_OtaReceiverStatus_t receiver_status = MPS_OtaReceiver_GetStatus();
  MPS_OtaStatusPayload_t payload;

  (void)memset(&payload, 0, sizeof(payload));
  payload.offset = receiver_status.next_offset;
  payload.status = receiver_status.status;
  payload.error = receiver_status.error;

  return (MPS_Publish("/sys/ota/status", &payload, sizeof(payload)) ==
          MPS_API_OK)
             ? MPS_OTA_TOPIC_ADAPTER_OK
             : MPS_OTA_TOPIC_ADAPTER_ERR_PUBLISH;
}

void MPS_OtaTopicAdapter_Init(void)
{
  MPS_OtaReceiver_Init();
}

MPS_OtaTopicAdapterResult_t MPS_OtaTopicAdapter_HandleFrame(
    const MPS_Frame_t *frame)
{
  MPS_OtaReceiverResult_t result;
  MPS_OtaTopicAdapterResult_t publish_result;

  if (frame == NULL) {
    return MPS_OTA_TOPIC_ADAPTER_ERR_BAD_ARG;
  }

  if ((frame->topic_id == MPS_TOPIC_OTA_CTRL) &&
      (frame->frame_type == MPS_FRAME_TYPE_OTA_CTRL)) {
    result = MPS_OtaReceiver_OnCtrl(frame->payload, frame->payload_len);
  } else if ((frame->topic_id == MPS_TOPIC_OTA_CHUNK) &&
             (frame->frame_type == MPS_FRAME_TYPE_OTA_CHUNK)) {
    result = MPS_OtaReceiver_OnChunk(frame->payload, frame->payload_len);
  } else {
    return MPS_OTA_TOPIC_ADAPTER_ERR_NOT_OTA;
  }

  publish_result = publish_status();
  if (publish_result != MPS_OTA_TOPIC_ADAPTER_OK) {
    return publish_result;
  }

  return (result == MPS_OTA_RECEIVER_OK) ? MPS_OTA_TOPIC_ADAPTER_OK
                                         : MPS_OTA_TOPIC_ADAPTER_ERR_RECEIVER;
}
