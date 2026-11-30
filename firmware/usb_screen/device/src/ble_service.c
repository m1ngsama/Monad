/* GAP peripheral from the tested diagnostic, plus one outbound BLE link.
 * NimBLE owns radio state. Only the UI task calls LVGL. */
#include "ui/badge_ui.h"
#include "esp_err.h"
#include "esp_timer.h"
#include "management.h"
#include "host/ble_gatt.h"
#include "host/ble_hs_mbuf.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_sm.h"
#include "host/ble_store.h"
#include "ui/cts_time.h"
#include "ui/ancs.h"
#include "ui/ams.h"
#include "ui/apps.h"
#include "ui/gadgetbridge.h"
#include "ui/timetiles.h"
#include <sys/time.h>
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <string.h>
#include <stdio.h>

static badge_state_t *state;
static QueueHandle_t updates,commands;
static badge_ble_info_t info={.enabled=true};
static uint8_t address_type;
static uint16_t incoming=BLE_HS_CONN_HANDLE_NONE,outgoing=BLE_HS_CONN_HANDLE_NONE;
static bool initialized,synchronized;
static struct ble_npl_event control;
static struct ble_npl_event notify_event;
static badge_ble_info_t observed;
static uint16_t status_value;
static bool subscribed;
/* Host-owned GATT client. No worker task, blocking scan or extra BLE stack. */
static struct ble_npl_callout hr_retry;
static badge_ble_device_t hr_target;
static bool hr_wanted;
static uint32_t hr_generation,hr_retry_ms=2000;
static uint16_t hr_start,hr_end,hr_value,hr_value_end,hr_cccd;
static portMUX_TYPE hr_guard=portMUX_INITIALIZER_UNLOCKED;
static badge_heart_rate_t hr_observed={.stale=true};
static const ble_uuid16_t hr_service_uuid=BLE_UUID16_INIT(0x180d);
static const ble_uuid128_t service_uuid=BLE_UUID128_INIT(1,0,0,0,0,0,0,0x80,0,0x40,0x42,0x41,0x43,0x54,0x42,0x4e);
static const ble_uuid128_t status_uuid=BLE_UUID128_INIT(2,0,0,0,0,0,0,0x80,0,0x40,0x42,0x41,0x43,0x54,0x42,0x4e);
static const ble_uuid128_t control_uuid=BLE_UUID128_INIT(3,0,0,0,0,0,0,0x80,0,0x40,0x42,0x41,0x43,0x54,0x42,0x4e);
/* Soliciting ANCS is what lists an accessory under iPhone Settings > Bluetooth. */
static const ble_uuid128_t ancs_uuid=BLE_UUID128_INIT(0xd0,0x00,0x2d,0x12,0x1e,0x4b,0x0f,0xa4,0x99,0x4e,0xce,0xb5,0x31,0xf4,0x05,0x79);
static const ble_uuid16_t cts_uuid=BLE_UUID16_INIT(0x1805),current_time_uuid=BLE_UUID16_INIT(0x2a2b),local_info_uuid=BLE_UUID16_INIT(0x2a0f);
static uint16_t pairing_conn=BLE_HS_CONN_HANDLE_NONE,cts_start,cts_end;
static int cts_zone=INT_MIN;
static struct {int64_t local_ms,at_us;int zone;bool fresh;} cts_pending;
static const ble_uuid128_t ancs_source_uuid=BLE_UUID128_INIT(0xbd,0x1d,0xa2,0x99,0xe6,0x25,0x58,0x8c,0xd9,0x42,0x01,0x63,0x0d,0x12,0xbf,0x9f);
static const ble_uuid128_t ancs_control_uuid=BLE_UUID128_INIT(0xd9,0xd9,0xaa,0xfd,0xbd,0x9b,0x21,0x98,0xa8,0x49,0xe1,0x45,0xf3,0xd8,0xd1,0x69);
static const ble_uuid128_t ancs_data_uuid=BLE_UUID128_INIT(0xfb,0x7b,0x7c,0xce,0x6a,0xb3,0x44,0xbe,0xb5,0x4b,0xd6,0x24,0xe9,0xc6,0xea,0x22);
/* One request at a time: ANCS answers on Data Source in order, so a queue keeps replies matched. */
enum { ANCS_QUEUE=8 };
static struct {
    uint16_t start,end,source,control,data,source_cccd,data_cccd;
    ancs_event_t queue[ANCS_QUEUE];int head,count,wanted;bool busy,naming;uint32_t call_uid;
    uint8_t reply[200];size_t got;char app[64];
} ancs;
static struct {char app[64],name[32];} app_names[8];static int app_name_next;
/* Apple Media Service: 89D3502B-0F36-433A-8EF4-C502AD55F8DC. */
static const ble_uuid128_t ams_uuid=BLE_UUID128_INIT(0xdc,0xf8,0x55,0xad,0x02,0xc5,0xf4,0x8e,0x3a,0x43,0x36,0x0f,0x2b,0x50,0xd3,0x89);
static const ble_uuid128_t ams_remote_uuid=BLE_UUID128_INIT(0xc2,0x51,0xca,0xf7,0x56,0x0e,0xdf,0xb8,0x8a,0x4a,0xb1,0x57,0xd8,0x81,0x3c,0x9b);
static const ble_uuid128_t ams_update_uuid=BLE_UUID128_INIT(0x02,0xc1,0x96,0xba,0x92,0xbb,0x0c,0x9a,0x1f,0x41,0x8d,0x80,0xce,0xab,0x7c,0x2f);
static struct {uint16_t start,end,remote,update,update_cccd;int step;} ams;
static ams_now_t now_playing={.state=-1};static int64_t now_at;
static portMUX_TYPE now_guard=portMUX_INITIALIZER_UNLOCKED;
typedef struct {char text[96];uint32_t uid;bool call,ended;} alert_t;
static bool media_now(badge_media_t *out);
void ble_service_media(int command);
void ble_service_key(int key);
static QueueHandle_t alerts;
void ble_store_config_init(void);
static int gatt_access(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctx,void *arg){
    (void)attr;int kind=(int)(intptr_t)arg;
    if(conn!=incoming)return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
    if(kind==1&&ctx->op==BLE_GATT_ACCESS_OP_READ_CHR){
        uint8_t status[MG_STATUS_BYTES];if(!management_ble_status(conn,status))return BLE_ATT_ERR_INSUFFICIENT_AUTHOR;
        return os_mbuf_append(ctx->om,status,sizeof(status))?BLE_ATT_ERR_INSUFFICIENT_RES:0;
    }
    if(ctx->op!=BLE_GATT_ACCESS_OP_WRITE_CHR)return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    uint8_t data[MG_MAX_COMMAND];uint16_t length=OS_MBUF_PKTLEN(ctx->om),copied=0;
    if(length>sizeof(data)||ble_hs_mbuf_to_flat(ctx->om,data,sizeof(data),&copied)||copied!=length)return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    int result;uint32_t generation,id;
    if(!management_ble_allowed(conn,&generation))result=MG_UNAUTHORIZED;
    else result=management_submit(data,length,generation,conn,&id);
    memset(data,0,sizeof(data));
    return result==MG_OK||result==MG_ACCEPTED?0:result==MG_UNAUTHORIZED?BLE_ATT_ERR_INSUFFICIENT_AUTHOR:result==MG_INVALID?BLE_ATT_ERR_VALUE_NOT_ALLOWED:0x80+result;
}
/* HID consumer control: a one-report remote (volume, play/pause, tracks). Volume Up is the camera shutter on iOS and Android. */
enum { HID_VOLUME_UP=1,HID_VOLUME_DOWN=2,HID_PLAY_PAUSE=4,HID_NEXT=8,HID_PREVIOUS=16 };
static const uint8_t hid_map[]={
    0x05,0x0C,0x09,0x01,0xA1,0x01,0x85,0x01,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x05,
    0x09,0xE9,0x09,0xEA,0x09,0xCD,0x09,0xB5,0x09,0xB6,0x81,0x02,0x95,0x03,0x81,0x01,0xC0};
static const uint8_t hid_info[]={0x11,0x01,0x00,0x02}; /* HID 1.11, no country, normally connectable */
static uint16_t hid_report_handle;static uint8_t hid_report;
static int hid_access(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctx,void *arg){
    (void)conn;(void)attr;int kind=(int)(intptr_t)arg;
    if(ctx->op==BLE_GATT_ACCESS_OP_WRITE_CHR)return kind==4?0:BLE_ATT_ERR_WRITE_NOT_PERMITTED; /* Control Point: suspend/exit */
    if(ctx->op==BLE_GATT_ACCESS_OP_READ_DSC){static const uint8_t ref[]={1,1};return os_mbuf_append(ctx->om,ref,2)?BLE_ATT_ERR_INSUFFICIENT_RES:0;}
    const void *v=kind==1?hid_map:kind==2?hid_info:&hid_report;size_t n=kind==1?sizeof(hid_map):kind==2?sizeof(hid_info):1;
    return os_mbuf_append(ctx->om,v,n)?BLE_ATT_ERR_INSUFFICIENT_RES:0;
}
static const struct ble_gatt_dsc_def hid_report_ref[]={
    {.uuid=BLE_UUID16_DECLARE(0x2908),.att_flags=BLE_ATT_F_READ|BLE_ATT_F_READ_ENC,.access_cb=hid_access,.arg=(void*)5},{0}};
static const struct ble_gatt_chr_def hid_characteristics[]={
    {.uuid=BLE_UUID16_DECLARE(0x2A4B),.access_cb=hid_access,.arg=(void*)1,.flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_READ_ENC},
    {.uuid=BLE_UUID16_DECLARE(0x2A4A),.access_cb=hid_access,.arg=(void*)2,.flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_READ_ENC},
    {.uuid=BLE_UUID16_DECLARE(0x2A4C),.access_cb=hid_access,.arg=(void*)4,.flags=BLE_GATT_CHR_F_WRITE_NO_RSP|BLE_GATT_CHR_F_WRITE_ENC},
    {.uuid=BLE_UUID16_DECLARE(0x2A4D),.access_cb=hid_access,.arg=(void*)3,.flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY|BLE_GATT_CHR_F_READ_ENC,
     .val_handle=&hid_report_handle,.descriptors=(struct ble_gatt_dsc_def*)hid_report_ref},
    {0}};
/* Nordic UART Service, as Gadgetbridge's Bangle.js support expects: it writes RX, subscribes to TX. */
static const ble_uuid128_t nus_uuid=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x01,0x00,0x40,0x6e);
static const ble_uuid128_t nus_rx_uuid=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x02,0x00,0x40,0x6e);
static const ble_uuid128_t nus_tx_uuid=BLE_UUID128_INIT(0x9e,0xca,0xdc,0x24,0x0e,0xe5,0xa9,0xe0,0x93,0xf3,0xa3,0xb5,0x03,0x00,0x40,0x6e);
static uint16_t nus_tx_handle;static bool nus_subscribed;
static gb_lines_t nus_lines;
static void gadgetbridge_line(const char *line,size_t n);
static int nus_access(uint16_t conn,uint16_t attr,struct ble_gatt_access_ctxt *ctx,void *arg){
    (void)attr;(void)arg;
    if(conn!=incoming||ctx->op!=BLE_GATT_ACCESS_OP_WRITE_CHR)return BLE_ATT_ERR_WRITE_NOT_PERMITTED;
    for(struct os_mbuf *om=ctx->om;om;om=SLIST_NEXT(om,om_next)){
        const uint8_t *p=om->om_data;size_t n=om->om_len,len;const char *line;
        while((line=gb_feed(&nus_lines,&p,&n,&len)))gadgetbridge_line(line,len);
    }
    return 0;
}
static const struct ble_gatt_chr_def nus_characteristics[]={
    /* Encrypted only: an unpaired phone must not be able to put text on the badge. */
    {.uuid=&nus_rx_uuid.u,.access_cb=nus_access,.flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_WRITE_NO_RSP|BLE_GATT_CHR_F_WRITE_ENC},
    {.uuid=&nus_tx_uuid.u,.access_cb=nus_access,.flags=BLE_GATT_CHR_F_NOTIFY|BLE_GATT_CHR_F_READ_ENC,.val_handle=&nus_tx_handle},
    {0}};
static const struct ble_gatt_chr_def characteristics[]={
    {.uuid=&status_uuid.u,.access_cb=gatt_access,.arg=(void*)1,.flags=BLE_GATT_CHR_F_READ|BLE_GATT_CHR_F_NOTIFY,.val_handle=&status_value},
    {.uuid=&control_uuid.u,.access_cb=gatt_access,.arg=(void*)2,.flags=BLE_GATT_CHR_F_WRITE},
    {0}
};
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&service_uuid.u,.characteristics=characteristics},
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=BLE_UUID16_DECLARE(0x1812),.characteristics=hid_characteristics},
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=&nus_uuid.u,.characteristics=nus_characteristics},{0}
};
static void notify_status(struct ble_npl_event *event){
    (void)event;uint8_t data[MG_STATUS_BYTES];
    if(subscribed&&management_ble_status(incoming,data)){
        struct os_mbuf *om=ble_hs_mbuf_from_flat(data,sizeof(data));if(om)ble_gatts_notify_custom(incoming,status_value,om);
    }
}
void ble_service_status_changed(void){if(initialized)ble_npl_eventq_put(nimble_port_get_dflt_eventq(),&notify_event);}
enum { ENABLE=1,SCAN,CONNECT,DISCONNECT,CONFIRM,FORGET,MEDIA,KEY };
typedef struct {int kind;bool flag;badge_ble_device_t device;} command_t;
static void advertise(void);
static int gap_event(struct ble_gap_event *event,void *arg);
static void publish(void){
    info.inbound=incoming!=BLE_HS_CONN_HANDLE_NONE;info.outbound=outgoing!=BLE_HS_CONN_HANDLE_NONE;
    info.heart_rate.stale=!badge_hr_fresh(&info.heart_rate,(uint32_t)(esp_timer_get_time()/1000));
    portENTER_CRITICAL(&hr_guard);hr_observed=info.heart_rate;portEXIT_CRITICAL(&hr_guard);
    xQueueOverwrite(updates,&info);
}
static void address(char *text,const uint8_t *a){snprintf(text,18,"%02X:%02X:%02X:%02X:%02X:%02X",a[5],a[4],a[3],a[2],a[1],a[0]);}
static bool hr_uuid_is(const ble_uuid_t *uuid,uint16_t value){
    if(uuid->type==BLE_UUID_TYPE_16)return BLE_UUID16(uuid)->value==value;
    if(uuid->type==BLE_UUID_TYPE_32)return BLE_UUID32(uuid)->value==value;
    const ble_uuid128_t expanded=BLE_UUID128_INIT(0xfb,0x34,0x9b,0x5f,0x80,0,0,0x80,0,0x10,0,0,value&255,value>>8,0,0);
    return uuid->type==BLE_UUID_TYPE_128&&!ble_uuid_cmp(uuid,&expanded.u);
}
static bool advertises_heart_rate(const struct ble_hs_adv_fields *fields){
    for(int i=0;i<fields->num_uuids16;i++)if(hr_uuid_is(&fields->uuids16[i].u,0x180d))return true;
    for(int i=0;i<fields->num_uuids32;i++)if(hr_uuid_is(&fields->uuids32[i].u,0x180d))return true;
    for(int i=0;i<fields->num_uuids128;i++)if(hr_uuid_is(&fields->uuids128[i].u,0x180d))return true;
    return fields->svc_data_uuid16_len>=2&&fields->svc_data_uuid16[0]==0x0d&&fields->svc_data_uuid16[1]==0x18;
}
static void remember_device(const struct ble_gap_disc_desc *report){
    if(!info.scanning)return;
    struct ble_hs_adv_fields fields;
    if(ble_hs_adv_parse_fields(&fields,report->data,report->length_data))return;
    bool heart_rate=advertises_heart_rate(&fields);
    int index=-1;
    for(int i=0;i<info.count;i++)if(info.devices[i].address_type==report->addr.type&&!memcmp(info.devices[i].address,report->addr.val,6)){index=i;break;}
    if(index<0){
        if(info.count<BADGE_BLE_DEVICES)index=info.count++;
        else {
            index=0;for(int i=1;i<info.count;i++)if(info.devices[i].heart_rate<info.devices[index].heart_rate||
                (info.devices[i].heart_rate==info.devices[index].heart_rate&&info.devices[i].rssi<info.devices[index].rssi))index=i;
            if((!heart_rate&&info.devices[index].heart_rate)||
               (heart_rate==info.devices[index].heart_rate&&report->rssi<=info.devices[index].rssi))return;
        }
        memset(&info.devices[index],0,sizeof(info.devices[index]));
        memcpy(info.devices[index].address,report->addr.val,6);info.devices[index].address_type=report->addr.type;
    }
    badge_ble_device_t *device=&info.devices[index];device->rssi=report->rssi;
    device->heart_rate|=heart_rate; /* ADV and scan response may carry different fields. */
    if(report->event_type==BLE_HCI_ADV_RPT_EVTYPE_ADV_IND||report->event_type==BLE_HCI_ADV_RPT_EVTYPE_DIR_IND)device->connectable=true;
    if(fields.name){
        size_t n=fields.name_len<32?fields.name_len:32;memcpy(device->name,fields.name,n);device->name[n]=0;
    }
}
static void hr_schedule_retry(void){
    info.heart_rate.has_measurement=false;
    if(!hr_wanted||!info.enabled)return;
    info.heart_rate.status=BADGE_HR_RECONNECTING;
    ble_npl_callout_reset(&hr_retry,ble_npl_time_ms_to_ticks32(hr_retry_ms));
    if(hr_retry_ms<30000)hr_retry_ms=hr_retry_ms>15000?30000:hr_retry_ms*2;
}
static void hr_stop(void){
    hr_wanted=false;hr_generation++;ble_npl_callout_stop(&hr_retry);
    info.heart_rate=(badge_heart_rate_t){.stale=true};
    hr_start=hr_end=hr_value=hr_value_end=hr_cccd=0;
}
static void hr_failure(int error){
    hr_generation++;info.heart_rate.error=error;info.heart_rate.has_measurement=false;
    info.heart_rate.status=BADGE_HR_ERROR;
    hr_value=0;
    if(outgoing!=BLE_HS_CONN_HANDLE_NONE)ble_gap_terminate(outgoing,BLE_ERR_REM_USER_CONN_TERM);
    else hr_schedule_retry();
    publish();
}
static bool hr_current(uint16_t conn,void *arg){
    return hr_wanted&&info.enabled&&conn==outgoing&&(uint32_t)(uintptr_t)arg==hr_generation;
}
static int hr_subscribed(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg){
    (void)attr;if(!hr_current(conn,arg))return 0;
    if(error->status){hr_failure(error->status);return 0;}
    info.heart_rate.status=BADGE_HR_CONNECTED;info.heart_rate.error=0;hr_retry_ms=2000;
    ble_npl_callout_reset(&hr_retry,ble_npl_time_ms_to_ticks32(5000));publish();return 0;
}
static int hr_descriptor(uint16_t conn,const struct ble_gatt_error *error,uint16_t value,const struct ble_gatt_dsc *dsc,void *arg){
    if(!hr_current(conn,arg))return 0;
    if(!error->status){
        if(value==hr_value&&hr_uuid_is(&dsc->uuid.u,0x2902))hr_cccd=dsc->handle;
        return 0;
    }
    if(error->status!=BLE_HS_EDONE||!hr_cccd){hr_failure(error->status==BLE_HS_EDONE?BLE_HS_ENOENT:error->status);return 0;}
    const uint8_t notify[]={1,0};info.heart_rate.status=BADGE_HR_SUBSCRIBING;publish();
    int rc=ble_gattc_write_flat(conn,hr_cccd,notify,sizeof(notify),hr_subscribed,arg);if(rc)hr_failure(rc);return 0;
}
static int hr_characteristic(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_chr *chr,void *arg){
    if(!hr_current(conn,arg))return 0;
    if(!error->status){
        if(!hr_value&&hr_uuid_is(&chr->uuid.u,0x2a37)&&(chr->properties&BLE_GATT_CHR_PROP_NOTIFY)){
            hr_value=chr->val_handle;hr_value_end=hr_end;
        }else if(hr_value&&chr->def_handle>hr_value&&chr->def_handle<=hr_value_end)hr_value_end=chr->def_handle-1;
        return 0;
    }
    if(error->status!=BLE_HS_EDONE||!hr_value||hr_value_end<=hr_value){hr_failure(error->status==BLE_HS_EDONE?BLE_HS_ENOENT:error->status);return 0;}
    int rc=ble_gattc_disc_all_dscs(conn,hr_value,hr_value_end,hr_descriptor,arg);if(rc)hr_failure(rc);return 0;
}
static int hr_service(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_svc *svc,void *arg){
    if(!hr_current(conn,arg))return 0;
    if(!error->status){if(!hr_start){hr_start=svc->start_handle;hr_end=svc->end_handle;}return 0;}
    if(error->status!=BLE_HS_EDONE||!hr_start){hr_failure(error->status==BLE_HS_EDONE?BLE_HS_ENOENT:error->status);return 0;}
    int rc=ble_gattc_disc_all_chrs(conn,hr_start,hr_end,hr_characteristic,arg);if(rc)hr_failure(rc);return 0;
}
static int connect_target(const badge_ble_device_t *device){
    ble_addr_t peer={.type=device->address_type};memcpy(peer.val,device->address,6);
    snprintf(info.outbound_name,sizeof(info.outbound_name),"%s",device->name);address(info.outbound_address,peer.val);
    if(hr_wanted){
        hr_generation++;hr_start=hr_end=hr_value=hr_value_end=hr_cccd=0;info.heart_rate.has_measurement=false;
        snprintf(info.heart_rate.device_name,sizeof(info.heart_rate.device_name),"%s",device->name);
        address(info.heart_rate.device_address,peer.val);info.heart_rate.rssi=device->rssi;
    }
    int rc=ble_gap_connect(address_type,&peer,10000,NULL,gap_event,(void*)1);info.connecting=rc==0;
    if(rc&&hr_wanted){info.heart_rate.error=rc;hr_schedule_retry();}
    return rc;
}
static void hr_reconnect(struct ble_npl_event *event){
    (void)event;if(!hr_wanted||!info.enabled)return;
    if(outgoing!=BLE_HS_CONN_HANDLE_NONE&&info.heart_rate.status==BADGE_HR_CONNECTED){
        int8_t rssi;
        if(!ble_gap_conn_rssi(outgoing,&rssi)&&rssi!=info.heart_rate.rssi){info.heart_rate.rssi=rssi;publish();}
        ble_npl_callout_reset(&hr_retry,ble_npl_time_ms_to_ticks32(5000));return;
    }
    if(!synchronized||info.scanning||info.connecting||outgoing!=BLE_HS_CONN_HANDLE_NONE){
        ble_npl_callout_reset(&hr_retry,ble_npl_time_ms_to_ticks32(1000));return;
    }
    /* Reconnect only the selected address, never guess a different same-name band. */
    int rc=connect_target(&hr_target);info.error=rc;publish();
}
static void advertise(void){
    if(!synchronized||!info.enabled||incoming!=BLE_HS_CONN_HANDLE_NONE)return;
    if(ble_gap_adv_active()){info.advertising=true;return;}
    /* 31-byte scan response: a shortened "Espruino" name plus the NUS UUID; the full GAP name is read on connect. */
    const char *name="Espruino";
    /* iOS Settings lists only accessories it recognises; the HID service and appearance qualify. */
    static const ble_uuid16_t hid=BLE_UUID16_INIT(0x1812);
    struct ble_hs_adv_fields fields={.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids16=&hid,.num_uuids16=1,.uuids16_is_complete=0,.appearance=0x03C0,.appearance_is_present=1,
        .sol_uuids128=&ancs_uuid,.sol_num_uuids128=1};
    /* Gadgetbridge matches the NUS UUID plus a name starting "Espruino". */
    struct ble_hs_adv_fields response={.name=(const uint8_t*)name,.name_len=strlen(name),.name_is_complete=0,
        .uuids128=(ble_uuid128_t*)&nus_uuid,.num_uuids128=1,.uuids128_is_complete=0};
    struct ble_gap_adv_params params={.conn_mode=BLE_GAP_CONN_MODE_UND,.disc_mode=BLE_GAP_DISC_MODE_GEN};
    int rc=ble_gap_adv_set_fields(&fields);
    if(!rc)rc=ble_gap_adv_rsp_set_fields(&response);
    if(!rc)rc=ble_gap_adv_start(address_type,NULL,BLE_HS_FOREVER,&params,gap_event,NULL);
    info.advertising=rc==0;if(rc)info.error=rc;
}
static const char *known_name(const char *app){
    for(int i=0;i<8;i++)if(*app_names[i].app&&!strcmp(app_names[i].app,app))return app_names[i].name;
    return NULL;
}
static void post_alert(const char *text,uint32_t uid,bool call,bool ended){
    alert_t a={.uid=uid,.call=call,.ended=ended};snprintf(a.text,sizeof(a.text),"%s",text);
    if(alerts)xQueueSend(alerts,&a,0);
}
static void ancs_next(uint16_t conn);
static void ams_begin(uint16_t conn);
static int ancs_written(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg){
    (void)attr;(void)arg;if(error->status){ancs.busy=ancs.naming=false;ancs.got=0;ancs_next(conn);}return 0;
}
static void ancs_next(uint16_t conn){
    if(ancs.busy||!ancs.count||!ancs.control)return;
    ancs_event_t e=ancs.queue[ancs.head];ancs.head=(ancs.head+1)%ANCS_QUEUE;ancs.count--;
    uint8_t cmd[8];size_t n=ancs_request(cmd,e.uid,e.category==ANCS_INCOMING_CALL);
    ancs.busy=true;ancs.got=0;ancs.wanted=e.category==ANCS_INCOMING_CALL?2:1;
    if(e.category==ANCS_INCOMING_CALL)ancs.call_uid=e.uid;
    if(ble_gattc_write_flat(conn,ancs.control,cmd,n,ancs_written,NULL)){ancs.busy=false;ancs_next(conn);}
}
static void ancs_shown(const ancs_attributes_t *a){
    if(a->uid==ancs.call_uid){
        char text[96];snprintf(text,sizeof(text),"来电 · %s",*a->title?a->title:"未知号码");
        post_alert(text,a->uid,true,false);return;
    }
    const char *name=known_name(a->app);
    if(name){char text[96];snprintf(text,sizeof(text),"%s · 新通知",name);post_alert(text,a->uid,false,false);return;}
    /* Unknown app: ask iOS for its display name, then show the notice. */
    uint8_t cmd[72];snprintf(ancs.app,sizeof(ancs.app),"%s",a->app);
    size_t n=ancs_request_app(cmd,ancs.app);ancs.naming=true;ancs.busy=true;ancs.got=0;
    if(ble_gattc_write_flat(incoming,ancs.control,cmd,n,ancs_written,NULL)){ancs.naming=ancs.busy=false;post_alert("新通知",a->uid,false,false);}
}
static void ancs_data(const uint8_t *p,size_t n){
    if(!ancs.busy)return;
    if(ancs.got+n>sizeof(ancs.reply)){ancs.busy=ancs.naming=false;ancs.got=0;ancs_next(incoming);return;}
    memcpy(ancs.reply+ancs.got,p,n);ancs.got+=n;
    int used;
    if(ancs.naming){
        char app[64],name[32];used=ancs_app_name(ancs.reply,ancs.got,app,sizeof(app),name,sizeof(name));
        if(!used)return;
        if(used>0){
            snprintf(app_names[app_name_next].app,sizeof(app_names[0].app),"%s",app);
            snprintf(app_names[app_name_next].name,sizeof(app_names[0].name),"%s",*name?name:"新通知");app_name_next=(app_name_next+1)%8;
            char text[96];snprintf(text,sizeof(text),"%s · 新通知",*name?name:"iPhone");post_alert(text,0,false,false);
        }
    }else {
        ancs_attributes_t a;used=ancs_attributes(ancs.reply,ancs.got,ancs.wanted,&a);
        if(!used)return;
        ancs.busy=false;ancs.got=0;
        if(used>0){ancs_shown(&a);if(ancs.busy)return;}
    }
    ancs.busy=ancs.naming=false;ancs.got=0;ancs_next(incoming);
}
static void ancs_source(const uint8_t *p,size_t n){
    ancs_event_t e;if(!ancs_event(p,n,&e))return;
    if(e.event==ANCS_REMOVED){if(e.uid==ancs.call_uid){ancs.call_uid=0;post_alert("",e.uid,true,true);}return;}
    if(e.event!=ANCS_ADDED||(e.flags&(ANCS_FLAG_PREEXISTING|ANCS_FLAG_SILENT)))return;
    info.notices++;
    if(ancs.count==ANCS_QUEUE){ancs.head=(ancs.head+1)%ANCS_QUEUE;ancs.count--;}
    ancs.queue[(ancs.head+ancs.count)%ANCS_QUEUE]=e;ancs.count++;
    ancs_next(incoming);
}
static int ancs_subscribed(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg);
/* Spec order: Data Source first, then Notification Source, so no reply can arrive unsubscribed. */
static void ancs_subscribe(uint16_t conn){
    static const uint8_t on[2]={1,0};
    if(ancs.data_cccd){uint16_t h=ancs.data_cccd;ancs.data_cccd=0;ble_gattc_write_flat(conn,h,on,2,ancs_subscribed,NULL);return;}
    if(ancs.source_cccd){uint16_t h=ancs.source_cccd;ancs.source_cccd=0;ble_gattc_write_flat(conn,h,on,2,ancs_subscribed,(void*)1);}
}
static int ancs_subscribed(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg){
    (void)attr;
    if(!error->status&&arg){info.notifications=true;publish();}
    if(arg)ams_begin(conn);else ancs_subscribe(conn);
    return 0;
}
static int ancs_descriptor(uint16_t conn,const struct ble_gatt_error *error,uint16_t chr,const struct ble_gatt_dsc *dsc,void *arg){
    if(!error->status&&dsc){
        if(!ble_uuid_cmp(&dsc->uuid.u,BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16))){if(arg)ancs.source_cccd=dsc->handle;else ancs.data_cccd=dsc->handle;}
        return 0;
    }
    /* Descriptors of Notification Source next, then subscribe. */
    if(!arg&&ancs.source){uint16_t end=ancs.source<ancs.data?ancs.data-1:ancs.end;ble_gattc_disc_all_dscs(conn,ancs.source,end,ancs_descriptor,(void*)1);return 0;}
    (void)chr;
    if(ancs.data_cccd||ancs.source_cccd)ancs_subscribe(conn);else ams_begin(conn);
    return 0;
}
static int ancs_characteristic(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_chr *chr,void *arg){
    (void)arg;
    if(!error->status&&chr){
        if(!ble_uuid_cmp(&chr->uuid.u,&ancs_source_uuid.u))ancs.source=chr->val_handle;
        else if(!ble_uuid_cmp(&chr->uuid.u,&ancs_control_uuid.u))ancs.control=chr->val_handle;
        else if(!ble_uuid_cmp(&chr->uuid.u,&ancs_data_uuid.u))ancs.data=chr->val_handle;
        return 0;
    }
    if(ancs.source&&ancs.control&&ancs.data){uint16_t end=ancs.data<ancs.source?ancs.source-1:ancs.end;ble_gattc_disc_all_dscs(conn,ancs.data,end,ancs_descriptor,NULL);}
    else ams_begin(conn);
    return 0;
}
static int ancs_service(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_svc *svc,void *arg){
    (void)arg;
    if(!error->status&&svc){ancs.start=svc->start_handle;ancs.end=svc->end_handle;return 0;}
    if(ancs.start)ble_gattc_disc_all_chrs(conn,ancs.start,ancs.end,ancs_characteristic,NULL);
    else ams_begin(conn);
    return 0;
}
/* After subscribing to Entity Update, register for player then track attributes, one write at a time. */
static int ams_written(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg){
    (void)attr;(void)arg;
    if(error->status)return 0;
    uint8_t cmd[4];
    if(ams.step==0){static const uint8_t on[2]={1,0};ams.step=1;ble_gattc_write_flat(conn,ams.update_cccd,on,2,ams_written,NULL);}
    else if(ams.step==1){ams.step=2;size_t n=ams_subscription(cmd,AMS_PLAYER);ble_gattc_write_flat(conn,ams.update,cmd,n,ams_written,NULL);}
    else if(ams.step==2){ams.step=3;size_t n=ams_subscription(cmd,AMS_TRACK);ble_gattc_write_flat(conn,ams.update,cmd,n,ams_written,NULL);}
    else if(ams.step==3){ams.step=4;info.media=true;publish();}
    return 0;
}
static int ams_descriptor(uint16_t conn,const struct ble_gatt_error *error,uint16_t chr,const struct ble_gatt_dsc *dsc,void *arg){
    (void)chr;(void)arg;
    if(!error->status&&dsc){if(!ble_uuid_cmp(&dsc->uuid.u,BLE_UUID16_DECLARE(BLE_GATT_DSC_CLT_CFG_UUID16)))ams.update_cccd=dsc->handle;return 0;}
    if(ams.update_cccd){struct ble_gatt_error ok={0};ams.step=0;ams_written(conn,&ok,NULL,NULL);}
    return 0;
}
static int ams_characteristic(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_chr *chr,void *arg){
    (void)arg;
    if(!error->status&&chr){
        if(!ble_uuid_cmp(&chr->uuid.u,&ams_remote_uuid.u))ams.remote=chr->val_handle;
        else if(!ble_uuid_cmp(&chr->uuid.u,&ams_update_uuid.u))ams.update=chr->val_handle;
        return 0;
    }
    if(ams.update){uint16_t end=ams.remote>ams.update?ams.remote-1:ams.end;ble_gattc_disc_all_dscs(conn,ams.update,end,ams_descriptor,NULL);}
    return 0;
}
static int ams_service(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_svc *svc,void *arg){
    (void)arg;
    if(!error->status&&svc){ams.start=svc->start_handle;ams.end=svc->end_handle;return 0;}
    if(ams.start)ble_gattc_disc_all_chrs(conn,ams.start,ams.end,ams_characteristic,NULL);
    return 0;
}
static void ams_begin(uint16_t conn){memset(&ams,0,sizeof(ams));ble_gattc_disc_svc_by_uuid(conn,&ams_uuid.u,ams_service,NULL);}
static void ancs_begin(uint16_t conn){
    memset(&ancs,0,sizeof(ancs));
    ble_gattc_disc_svc_by_uuid(conn,&ancs_uuid.u,ancs_service,NULL);
}
/* Android through Gadgetbridge: same alerts, time and now-playing paths as the iPhone services. */
static uint32_t gb_call;
static void nus_send(const char *text){
    if(!nus_subscribed||incoming==BLE_HS_CONN_HANDLE_NONE)return;
    struct os_mbuf *om=ble_hs_mbuf_from_flat(text,strlen(text));if(om)ble_gatts_notify_custom(incoming,nus_tx_handle,om);
}
static void gadgetbridge_line(const char *line,size_t n){
    gb_message_t m;if(!gb_parse(line,n,&m))return;
    char text[96];
    if(m.type==GB_NOTIFY){
        info.notices++;info.android=true;
        snprintf(text,sizeof(text),"%s · 新通知",*m.src?m.src:"Android");post_alert(text,0,false,false);
    }else if(m.type==GB_CALL){
        info.android=true;
        if(!strcmp(m.cmd,"incoming")){gb_call++;snprintf(text,sizeof(text),"来电 · %s",*m.name?m.name:"未知号码");post_alert(text,gb_call|0x80000000u,true,false);}
        else post_alert("",gb_call|0x80000000u,true,true);
    }else if(m.type==GB_TIME){
        info.android=true;
        /* setTime is UTC; without a zone the badge keeps its own and converts with it. */
        int zone=m.has_zone?m.zone_minutes:timetiles_zone_minutes();
        portENTER_CRITICAL(&hr_guard);
        cts_pending=(typeof(cts_pending)){.local_ms=(m.unix_s+zone*60LL)*1000,.at_us=esp_timer_get_time(),.zone=m.has_zone?zone:INT_MIN,.fresh=true};
        portEXIT_CRITICAL(&hr_guard);
        /* A notification over 20 bytes tells Gadgetbridge it may use the larger MTU. */
        nus_send("{\"t\":\"ver\",\"fw\":\"" UI_VERSION "\",\"hw\":\"CABadge\"}\r\n");
    }else if(m.type==GB_MUSIC_INFO||m.type==GB_MUSIC_STATE){
        info.android=true;
        portENTER_CRITICAL(&now_guard);
        if(m.type==GB_MUSIC_INFO){
            snprintf(now_playing.title,sizeof(now_playing.title),"%s",m.track);snprintf(now_playing.artist,sizeof(now_playing.artist),"%s",m.artist);
            snprintf(now_playing.player,sizeof(now_playing.player),"Android");now_playing.duration=m.dur;
        }else {now_playing.state=!strcmp(m.state,"play")?1:0;now_playing.rate=1;now_playing.elapsed=m.position;}
        now_playing.revision++;now_at=esp_timer_get_time();
        portEXIT_CRITICAL(&now_guard);
    }
    publish();
}
static void count_bonds(void){int n=0;ble_store_util_count(BLE_STORE_OBJ_TYPE_PEER_SEC,&n);info.bonds=n;}
static int cts_time(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg){
    (void)conn;(void)arg;uint8_t data[10];uint16_t n=0;int64_t local;
    if(!attr){ancs_begin(conn);return 0;}
    if(error->status||ble_hs_mbuf_to_flat(attr->om,data,sizeof(data),&n)||!cts_local_ms(data,n,&local))return 0;
    portENTER_CRITICAL(&hr_guard);
    cts_pending=(typeof(cts_pending)){.local_ms=local,.at_us=esp_timer_get_time(),.zone=cts_zone,.fresh=true};
    portEXIT_CRITICAL(&hr_guard);
    return 0;
}
static int cts_local(uint16_t conn,const struct ble_gatt_error *error,struct ble_gatt_attr *attr,void *arg){
    (void)arg;uint8_t data[2];uint16_t n=0;
    if(!error->status&&attr){if(!ble_hs_mbuf_to_flat(attr->om,data,sizeof(data),&n))cts_zone=cts_zone_minutes(data,n);return 0;}
    ble_gattc_read_by_uuid(conn,cts_start,cts_end,&current_time_uuid.u,cts_time,NULL);
    return 0;
}
static int cts_service(uint16_t conn,const struct ble_gatt_error *error,const struct ble_gatt_svc *svc,void *arg){
    (void)arg;
    if(!error->status&&svc){cts_start=svc->start_handle;cts_end=svc->end_handle;return 0;}
    if(cts_start){cts_zone=INT_MIN;ble_gattc_read_by_uuid(conn,cts_start,cts_end,&local_info_uuid.u,cts_local,NULL);}
    else ancs_begin(conn);
    return 0;
}
static int gap_event(struct ble_gap_event *event,void *arg){
    bool central=arg==(void*)1;
    switch(event->type){
    case BLE_GAP_EVENT_SUBSCRIBE:
        if(event->subscribe.conn_handle==incoming&&event->subscribe.attr_handle==status_value)subscribed=event->subscribe.cur_notify;
        if(event->subscribe.conn_handle==incoming&&event->subscribe.attr_handle==nus_tx_handle)nus_subscribed=event->subscribe.cur_notify;
        return 0;
    case BLE_GAP_EVENT_DISC:
        remember_device(&event->disc);return 0;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        info.scanning=false;
        for(int i=0;i<info.count;i++)for(int j=i+1;j<info.count;j++)if(info.devices[j].heart_rate>info.devices[i].heart_rate||
            (info.devices[j].heart_rate==info.devices[i].heart_rate&&info.devices[j].rssi>info.devices[i].rssi)){
            badge_ble_device_t swap=info.devices[i];info.devices[i]=info.devices[j];info.devices[j]=swap;
        }
        break;
    case BLE_GAP_EVENT_CONNECT:
        if(central)info.connecting=false;else info.advertising=false;
        if(event->connect.status==0){
            uint16_t handle=event->connect.conn_handle;
            if(central)outgoing=handle;else incoming=handle;
            struct ble_gap_conn_desc desc;
            if(ble_gap_conn_find(handle,&desc)==0)address(central?info.outbound_address:info.inbound_address,desc.peer_id_addr.val);
            info.error=0;
            if(!info.enabled)ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
            else if(!central)ble_gap_security_initiate(handle);
            else if(central&&hr_wanted){
                info.heart_rate.status=BADGE_HR_DISCOVERING;
                int rc=ble_gattc_disc_svc_by_uuid(handle,&hr_service_uuid.u,hr_service,(void*)(uintptr_t)hr_generation);
                if(rc)hr_failure(rc);
            }
            else if(central&&info.heart_rate.status==BADGE_HR_IDLE&&hr_target.heart_rate)ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
        }else info.error=info.enabled?event->connect.status:0;
        if(central&&event->connect.status&&hr_wanted){info.heart_rate.error=event->connect.status;hr_schedule_retry();}
        advertise();break;
    case BLE_GAP_EVENT_DISCONNECT:
        management_ble_disconnect(event->disconnect.conn.conn_handle);
        if(event->disconnect.conn.conn_handle==incoming)subscribed=false;
        if(event->disconnect.conn.conn_handle==incoming){incoming=BLE_HS_CONN_HANDLE_NONE;info.inbound_address[0]=0;info.encrypted=info.time_synced=info.notifications=info.media=info.android=nus_subscribed=false;nus_lines.used=0;memset(&ancs,0,sizeof(ancs));memset(&ams,0,sizeof(ams));
            portENTER_CRITICAL(&now_guard);now_playing=(ams_now_t){.state=-1,.revision=now_playing.revision+1};portEXIT_CRITICAL(&now_guard);post_alert("",0,true,true);}
        if(event->disconnect.conn.conn_handle==pairing_conn){pairing_conn=BLE_HS_CONN_HANDLE_NONE;info.passkey=0;}
        if(event->disconnect.conn.conn_handle==outgoing){
            outgoing=BLE_HS_CONN_HANDLE_NONE;info.outbound_address[0]=info.outbound_name[0]=0;
            hr_generation++;hr_value=0;
            if(hr_wanted){if(!info.heart_rate.error)info.heart_rate.error=event->disconnect.reason;hr_schedule_retry();}
        }
        info.error=0;advertise();break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        info.advertising=false;advertise();break;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        if(event->passkey.params.action!=BLE_SM_IOACT_NUMCMP)return 0;
        pairing_conn=event->passkey.conn_handle;info.passkey=event->passkey.params.numcmp?event->passkey.params.numcmp:1000000;
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if(event->enc_change.conn_handle==pairing_conn){pairing_conn=BLE_HS_CONN_HANDLE_NONE;info.passkey=0;}
        if(event->enc_change.conn_handle!=incoming)return 0;
        info.encrypted=event->enc_change.status==0;count_bonds();
        if(info.encrypted){cts_start=cts_end=0;ble_gattc_disc_svc_by_uuid(incoming,&cts_uuid.u,cts_service,NULL);}
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:{
        /* The phone forgot this badge: drop the stale bond so pairing can start again. */
        struct ble_gap_conn_desc desc;
        if(!ble_gap_conn_find(event->repeat_pairing.conn_handle,&desc))ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_NOTIFY_RX:
        if(event->notify_rx.conn_handle==incoming&&event->notify_rx.attr_handle&&
           (event->notify_rx.attr_handle==ancs.source||event->notify_rx.attr_handle==ancs.data)){
            uint8_t data[200];uint16_t n=0;
            if(ble_hs_mbuf_to_flat(event->notify_rx.om,data,sizeof(data),&n))return 0;
            if(event->notify_rx.attr_handle==ancs.source)ancs_source(data,n);else ancs_data(data,n);
            break;
        }
        if(event->notify_rx.conn_handle==incoming&&ams.update&&event->notify_rx.attr_handle==ams.update){
            uint8_t data[200];uint16_t n=0;
            if(ble_hs_mbuf_to_flat(event->notify_rx.om,data,sizeof(data),&n))return 0;
            portENTER_CRITICAL(&now_guard);
            if(ams_update(&now_playing,data,n))now_at=esp_timer_get_time();
            portEXIT_CRITICAL(&now_guard);
            return 0;
        }
        if(event->notify_rx.conn_handle!=outgoing||event->notify_rx.attr_handle!=hr_value||!hr_wanted)return 0;
        {
            uint8_t data[3];uint16_t bpm;size_t n=OS_MBUF_PKTLEN(event->notify_rx.om);
            size_t copied=n<sizeof(data)?n:sizeof(data);
            if(os_mbuf_copydata(event->notify_rx.om,0,copied,data)||!badge_hr_parse(data,copied,&bpm))info.heart_rate.invalid_packets++;
            else {info.heart_rate.bpm=bpm;info.heart_rate.has_measurement=true;
                info.heart_rate.last_update_ms=(uint32_t)(esp_timer_get_time()/1000);info.heart_rate.notifications++;}
        }
        break;
    default:return 0;
    }
    publish();return 0;
}
static void apply_control(struct ble_npl_event *event){
    (void)event;command_t command;
    while(xQueueReceive(commands,&command,0)==pdTRUE){
        int rc=0;info.error=0;
        if(command.kind==ENABLE){
            info.enabled=command.flag;
            if(info.enabled)advertise();
            else {
                hr_stop();
                management_close();
                if(ble_gap_disc_active())ble_gap_disc_cancel();
                if(info.connecting)ble_gap_conn_cancel();
                info.scanning=false;info.connecting=false;info.count=0;
                if(ble_gap_adv_active())ble_gap_adv_stop();
                info.advertising=false;
                if(incoming!=BLE_HS_CONN_HANDLE_NONE)ble_gap_terminate(incoming,BLE_ERR_REM_USER_CONN_TERM);
                if(outgoing!=BLE_HS_CONN_HANDLE_NONE)ble_gap_terminate(outgoing,BLE_ERR_REM_USER_CONN_TERM);
            }
        }else if(command.kind==DISCONNECT){
            uint16_t handle=command.flag?outgoing:incoming;
            if(command.flag){hr_stop();if(info.connecting)ble_gap_conn_cancel();}
            if(handle!=BLE_HS_CONN_HANDLE_NONE)rc=ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
        }else if(command.kind==CONFIRM){
            if(pairing_conn!=BLE_HS_CONN_HANDLE_NONE){
                struct ble_sm_io io={.action=BLE_SM_IOACT_NUMCMP,.numcmp_accept=command.flag};
                rc=ble_sm_inject_io(pairing_conn,&io);
            }
            info.passkey=0;
        }else if(command.kind==MEDIA){
            uint8_t op=command.device.address[0];
            if(incoming!=BLE_HS_CONN_HANDLE_NONE&&ams.remote)rc=ble_gattc_write_flat(incoming,ams.remote,&op,1,NULL,NULL);
            else if(nus_subscribed){
                static const char *const names[]={"play","pause","playpause","next","previous","volumeup","volumedown"};
                char line[48];snprintf(line,sizeof(line),"{\"t\":\"music\",\"n\":\"%s\"}\r\n",names[op<7?op:2]);nus_send(line);
            }
        }else if(command.kind==KEY){
            /* Press then release; the host sees one key stroke. */
            if(incoming!=BLE_HS_CONN_HANDLE_NONE&&info.encrypted)for(int i=0;i<2;i++){
                hid_report=i?0:command.device.address[0];
                struct os_mbuf *om=ble_hs_mbuf_from_flat(&hid_report,1);if(om)rc=ble_gatts_notify_custom(incoming,hid_report_handle,om);
            }else rc=BLE_HS_ENOTCONN;
        }else if(command.kind==FORGET){
            if(incoming!=BLE_HS_CONN_HANDLE_NONE)ble_gap_terminate(incoming,BLE_ERR_REM_USER_CONN_TERM);
            rc=ble_store_clear();count_bonds();
        }else if(!info.enabled||!synchronized)rc=BLE_HS_EDISABLED;
        else if(command.kind==SCAN){
            if(info.connecting||info.scanning)rc=BLE_HS_EBUSY;
            else {
                struct ble_gap_disc_params params={.passive=0,.filter_duplicates=0,.itvl=160,.window=20};
                info.count=0;
                rc=ble_gap_disc(address_type,8000,&params,gap_event,(void*)2);info.scanning=rc==0;
            }
        }else if(command.kind==CONNECT){
            if(outgoing!=BLE_HS_CONN_HANDLE_NONE||info.connecting)rc=BLE_HS_EBUSY;
            else if(!command.device.connectable)rc=BLE_HS_EINVAL;
            else {
                if(ble_gap_disc_active())ble_gap_disc_cancel();
                info.scanning=false;
                hr_stop();hr_target=command.device;hr_wanted=command.device.heart_rate;hr_retry_ms=2000;
                if(hr_wanted)info.heart_rate.status=BADGE_HR_CONNECTING;
                rc=connect_target(&command.device);
            }
        }
        if(rc)info.error=rc;
        publish();
    }
}
static int request(command_t command){
    if(!initialized){badge_ui_ble_message("蓝牙初始化失败，请重启");return MG_FAILED;}
    if(xQueueSend(commands,&command,0)!=pdTRUE){badge_ui_ble_message("操作排队中，请稍后重试");return MG_BUSY;}
    ble_npl_eventq_put(nimble_port_get_dflt_eventq(),&control);
    return MG_OK;
}
static void enable(bool on){if(!on)management_close();request((command_t){.kind=ENABLE,.flag=on});}
/* Rest switches BLE off only if it was on, and only when no device is using it. */
static bool rested;
bool ble_service_rest(bool rest){
    if(!initialized||rest==rested)return true;
    if(rest){
        if(!observed.enabled)return true;
        if(observed.inbound||observed.outbound||observed.connecting||observed.scanning)return false;
        if(request((command_t){.kind=ENABLE,.flag=false})!=MG_OK)return false;
        rested=true;return true;
    }
    rested=false;return request((command_t){.kind=ENABLE,.flag=true})==MG_OK;
}
static void scan(void){request((command_t){.kind=SCAN});}
static void connect_device(const badge_ble_device_t *device){request((command_t){.kind=CONNECT,.device=*device});}
static void disconnect(bool outgoing_link){request((command_t){.kind=DISCONNECT,.flag=outgoing_link});}
static void confirm(bool accept){request((command_t){.kind=CONFIRM,.flag=accept});}
static void forget(void){request((command_t){.kind=FORGET});}
static void synced(void){
    synchronized=ble_hs_id_infer_auto(0,&address_type)==0;
    count_bonds();
    if(synchronized){advertise();if(hr_wanted)hr_schedule_retry();}else info.error=BLE_HS_EUNKNOWN;publish();
}
static void reset(int reason){
    management_ble_disconnect(incoming);subscribed=false;
    synchronized=false;incoming=outgoing=BLE_HS_CONN_HANDLE_NONE;
    hr_generation++;hr_value=0;info.heart_rate.has_measurement=false;ble_npl_callout_stop(&hr_retry);
    if(hr_wanted)info.heart_rate.status=BADGE_HR_RECONNECTING;
    info.advertising=info.scanning=info.connecting=info.encrypted=info.time_synced=false;
    pairing_conn=BLE_HS_CONN_HANDLE_NONE;info.passkey=0;
    info.error=reason?reason:BLE_HS_EUNKNOWN;publish();
}
static void host_task(void *arg){(void)arg;nimble_port_run();nimble_port_freertos_deinit();}
void ble_service_init(badge_state_t *value){
    state=value;state->ble_connected=-1;
    const badge_ble_actions_t actions={.enable=enable,.scan=scan,.connect=connect_device,.disconnect=disconnect,.confirm=confirm,.forget=forget};badge_ui_ble_bind(&actions);
    updates=xQueueCreate(1,sizeof(info));commands=xQueueCreate(8,sizeof(command_t));alerts=xQueueCreate(4,sizeof(alert_t));
    int rc=updates&&commands&&alerts?nimble_port_init():ESP_ERR_NO_MEM;
    if(rc){info.enabled=false;info.error=rc;observed=info;badge_ui_ble_update(&info);return;}
    ble_svc_gap_init();ble_svc_gatt_init();
    ble_svc_gap_device_appearance_set(0x03C0);
    if(ble_svc_gap_device_name_set("Espruino CABadge")!=0||ble_gatts_count_cfg(services)||ble_gatts_add_svcs(services)){
        nimble_port_deinit();info.error=BLE_HS_EUNKNOWN;badge_ui_ble_update(&info);return;
    }
    ble_npl_event_init(&control,apply_control,NULL);
    ble_npl_event_init(&notify_event,notify_status,NULL);
    if(ble_npl_callout_init(&hr_retry,nimble_port_get_dflt_eventq(),hr_reconnect,NULL)){
        nimble_port_deinit();info.enabled=false;info.error=ESP_ERR_NO_MEM;observed=info;badge_ui_ble_update(&info);return;
    }
    badge_media_now=media_now;badge_media_command=ble_service_media;badge_remote_key=ble_service_key;
    ble_hs_cfg.sync_cb=synced;ble_hs_cfg.reset_cb=reset;ble_hs_cfg.store_status_cb=ble_store_util_status_rr;
    /* Numeric comparison: the badge shows six digits and the user confirms them on both screens. */
    ble_hs_cfg.sm_io_cap=BLE_HS_IO_DISPLAY_YESNO;ble_hs_cfg.sm_bonding=1;ble_hs_cfg.sm_mitm=1;ble_hs_cfg.sm_sc=1;
    /* iPhones use resolvable private addresses, so the identity key is needed to recognise them later. */
    ble_hs_cfg.sm_our_key_dist=ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_store_config_init();
    initialized=true;nimble_port_freertos_init(host_task);
}
void ble_service_poll(void){
    badge_ble_info_t current;
    bool changed=false,refresh=false;
    if(updates&&xQueueReceive(updates,&current,0)==pdTRUE){
        refresh=observed.enabled!=current.enabled||observed.advertising!=current.advertising||
            observed.scanning!=current.scanning||observed.connecting!=current.connecting||
            observed.inbound!=current.inbound||observed.outbound!=current.outbound||observed.error!=current.error;
        current.time_synced=current.inbound&&observed.time_synced;
        observed=current;
        state->ble_connected=current.inbound||current.outbound?1:current.error?-1:0;
        changed=true;
    }
    bool stale=!badge_hr_fresh(&observed.heart_rate,(uint32_t)(esp_timer_get_time()/1000));
    if(observed.heart_rate.stale!=stale){observed.heart_rate.stale=stale;changed=true;}
    static uint32_t shown_passkey;
    if(observed.passkey!=shown_passkey){shown_passkey=observed.passkey;badge_ui_pairing(shown_passkey,confirm);}
    portENTER_CRITICAL(&hr_guard);typeof(cts_pending) clock=cts_pending;cts_pending.fresh=false;portEXIT_CRITICAL(&hr_guard);
    if(clock.fresh&&timetiles_set_clock(clock.local_ms+(esp_timer_get_time()-clock.at_us)/1000,clock.zone)){
        static bool told;if(!told){told=true;badge_ui_notice("已同步手机时间");}
        observed.time_synced=true;changed=true;
    }
    alert_t a;static uint32_t ringing;
    while(alerts&&xQueueReceive(alerts,&a,0)==pdTRUE){
        if(a.ended){if(ringing&&(!a.uid||a.uid==ringing)){ringing=0;badge_ui_alert("",0);}continue;}
        if(a.call)ringing=a.uid;
        badge_ui_sleep(false);badge_ui_alert(a.text,a.call?30000:4000);
    }
    if(changed)badge_ui_ble_update(&observed);
    if(refresh)badge_ui_refresh();
}
void ble_service_heart_rate_snapshot(badge_heart_rate_t *out){
    portENTER_CRITICAL(&hr_guard);*out=hr_observed;portEXIT_CRITICAL(&hr_guard);
    out->stale=!badge_hr_fresh(out,(uint32_t)(esp_timer_get_time()/1000));
    if(out->stale)out->bpm=0;
}
/* Media remote, from the UI task: forwarded to the NimBLE task like every other command. */
/* Remote key: Volume Up doubles as the camera shutter. */
void ble_service_key(int key){command_t c={.kind=KEY};c.device.address[0]=(uint8_t)(key==1?HID_VOLUME_UP:key==2?HID_PLAY_PAUSE:key==3?HID_NEXT:key==4?HID_PREVIOUS:HID_VOLUME_DOWN);request(c);}
void ble_service_media(int command){command_t c={.kind=MEDIA};c.device.address[0]=(uint8_t)command;request(c);}
bool ble_service_now_playing(ams_now_t *out,float *position){
    portENTER_CRITICAL(&now_guard);*out=now_playing;int64_t at=now_at;portEXIT_CRITICAL(&now_guard);
    if(position)*position=ams_position(out,at?(esp_timer_get_time()-at)/1e6f:0);
    return out->state>=0||*out->title;
}
static bool media_now(badge_media_t *out){
    ams_now_t n;float position;bool any=ble_service_now_playing(&n,&position);
    bool linked=observed.media||observed.android;
    *out=(badge_media_t){.position=position,.duration=n.duration,.playing=n.state==1,.linked=linked,.revision=n.revision*2+linked};
    snprintf(out->player,sizeof(out->player),"%s",n.player);snprintf(out->artist,sizeof(out->artist),"%s",n.artist);snprintf(out->title,sizeof(out->title),"%s",n.title);
    return any;
}
void ble_service_snapshot(badge_ble_info_t *out){*out=observed;if(!initialized){out->enabled=false;out->error=info.error?info.error:BLE_HS_EDISABLED;}}
int ble_service_control(const uint8_t *data,size_t n){
    (void)n;if(!initialized)return MG_FAILED;
    if(data[1]==MG_BLE_ENABLE){if(!data[2])management_close();return request((command_t){.kind=ENABLE,.flag=data[2]});}
    if(!observed.enabled)return MG_FAILED;
    if(data[1]==MG_BLE_DISCONNECT)return request((command_t){.kind=DISCONNECT,.flag=data[2]});
    if(observed.scanning||observed.connecting)return MG_BUSY;
    if(data[1]==MG_BLE_SCAN)return request((command_t){.kind=SCAN});
    if(data[1]==MG_BLE_CONNECT){
        if(observed.outbound)return MG_BUSY;
        for(int i=0;i<observed.count;i++){
            badge_ble_device_t *d=&observed.devices[i];
            if(d->address_type==data[2]&&!memcmp(d->address,data+3,6)&&d->connectable)return request((command_t){.kind=CONNECT,.device=*d});
        }
        return MG_INVALID;
    }
    return MG_INVALID;
}
