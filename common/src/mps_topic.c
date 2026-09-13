#include "mps_topic.h"
#include "mps_topic_catalog.h"

uint8_t MPS_Topic_IsKnown(uint16_t topic_id)
{
  return MPS_TopicCatalog_IsKnownId(topic_id);
}

const char *MPS_Topic_Name(uint16_t topic_id)
{
  return MPS_TopicCatalog_Name(topic_id);
}
