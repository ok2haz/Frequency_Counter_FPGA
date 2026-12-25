/**
  ******************************************************************************
  * @file    lwip_app.c
  * @brief   lwIP (NO_SYS=1) na CM4 — init, obsluha ze smycky, DHCP klient.
  *
  * PROC NO_SYS=1 (rozhodnuti F4): CM4 je dnes holá `while(1)` smycka bez RTOS.
  * Raw API + polling je tedy nejmensi mozny zasah — nepridava FreeRTOS, jeho
  * heap ani dalsi stacky do 128 KB, ktere CM4 ma. Kdyby pozdeji prisel webserver
  * (F7) a chtel blokujici sockety, da se prejit na NO_SYS=0; do te doby by RTOS
  * byl jen rezie navic.
  *
  * ⚠️ DEGRADACE: kdyz ETH nenabehlo (`heth.gState != READY`, typicky stoji RMII
  * REF_CLK), `ethernetif_init` necha rozhrani "down" a tenhle modul dal jen tise
  * tika. CM4 tim NEUMIRA — konektivita smi chybet, viz `g_init_nonfatal` v main.c.
  *
  * ⚠️ Staticka IP zatim NENI: okno SIT na CM7 (s_view=35) sice uklada DHCP on/off
  * a rucni adresu do syscfg, ale IPC snapshot tahle pole zatim nenese. Do te doby
  * jede vzdy DHCP. Doplnit spolu s rozsirenim snapshotu.
  ******************************************************************************
  */

#include "lwip_app.h"

#include "lwip/init.h"
#include "lwip/netif.h"
#include "lwip/timeouts.h"
#include "lwip/dhcp.h"
#include "lwip/udp.h"
#include "lwip/igmp.h"
#include "netif/etharp.h"
#include <string.h>
#include <stdio.h>

#include "ethernetif.h"
#include "eth.h"        /* heth — vlastni ho generovany eth.c */
#include "ipc_cm4.h"    /* publikace stavu linky/IP do CM7 */
#include "scpi_tcp.h"   /* SCPI server port 5025 (F6 / W3) */
#include "httpd_min.h"  /* HTTP server port 80: /api/state + /api/scpi (W4) */

/* Sitove rozhrani. Jedno, natvrdo — CM4 ma jeden ETH. */
static struct netif s_netif;

/* ⚠️ 1 = `low_level_init` se dostal az za `LAN8742_RegisterBusIO`, tedy PHY driver ma
 * naplnene IO callbacky. Bez tehle pojistky by degradovana cesta CM4 ZABILA:
 * kdyz ETH nenabehne (typicky stoji RMII REF_CLK), `low_level_init` se vraci JESTE PRED
 * registraci IO — jenze `ethernet_link_check_state()` se z `lwip_app_process()` vola dal
 * kazdych 200 ms a `LAN8742_GetLinkState()` dela `pObj->IO.ReadReg(...)` BEZ kontroly na
 * NULL (viz lan8742.c). Volani NULL ukazatele = HardFault do ctvrt sekundy, tedy presne
 * to, cemu mela degradace zabranit. */
static uint8_t s_if_ok;

/* Kontrola linky se nedela kazdou iteraci: `LAN8742_GetLinkState` je nekolik
 * MDIO transakci (kazda ~desitky us) a stav linky se nemeni casteji nez lidsky.
 * 200 ms je dost rychle pro UI a levne pro smycku. */
#define LINK_CHECK_MS   200u
static uint32_t s_link_next_ms;

/* Posledni publikovany stav — publikuje se jen pri ZMENE, at se po IPC
 * netlucou zbytecne zapisy (CM7 to stejne cte az 2x/s). */
static uint8_t  s_pub_link = 0xFFu, s_pub_speed = 0xFFu, s_pub_duplex = 0xFFu;
static uint32_t s_pub_ip   = 0xFFFFFFFFu;

/* ══════════════ mDNS responder (`gpsdo.local`) — v12 (#2) ═══════════════════
 * Rucne psany (jako httpd/scpi_tcp), protoze vendorovany lwIP `mdns` modul neni
 * v projektu (jen hlavicky). Odpovida na A-dotaz pro `gpsdo.local` na
 * 224.0.0.251:5353 -> na siti se pristroj najde jmenem misto IP.
 * ⚠️ BEST-EFFORT, NEOVERENO NA HW: zavisi na tom, ze MAC prijme multicast
 * (PassAllMulticast, nastaveno nize) a ze igmp join projde. Kdyz cokoli selze,
 * CM4 bezi dal (jako `gps glonass` je opt-in a neskodny pri NAKu). */
#define MDNS_HOST   "gpsdo"           /* -> gpsdo.local */
static struct udp_pcb *s_mdns;
static uint8_t s_mdns_joined;

/* ── v34: DNS-SD (RFC 6763) -- sluzby `_http._tcp`, `_lxi._tcp` (LXI discovery) a `_scpi-raw._tcp`, instance "GPSDO". ─────────────
 * Odpovida na PTR dotaz po typu sluzby (+ SRV/TXT/A jako dodatecne zaznamy), na SRV/TXT dotaz po instanci, na A dotaz po
 * `gpsdo.local` a na vycet typu `_services._dns-sd._udp.local`. Zpracuje se jen PRVNI otazka v paketu (Bonjour/Avahi/Windows posilaji
 * jednu na paket). Bez kompresi jmen v odpovedi a bez probingu (viz hlavicka bloku mDNS vyse: best-effort). */
typedef struct { const char *type; uint16_t port; const char *txt[4]; } md_svc_t;
static const md_svc_t MD_SVC[3] = {
    { "_http._tcp",      80,   { "path=/", NULL } },
    { "_lxi._tcp",       80,   { "txtvers=1", "Manufacturer=OK2HAZ", "Model=GPSDO-FPGA", "path=/lxi/identification" } },
    { "_scpi-raw._tcp",  5025, { "txtvers=1", NULL } },
};
#define MD_INST "gpsdo"
static uint8_t s_md_tx[480];

/* teckovane jmeno -> label format; vraci novy ukazatel zapisu */
static uint8_t *md_w_name(uint8_t *o, const char *dotted)
{
    while (*dotted) {
        const char *e = dotted;
        while (*e && *e != '.') e++;
        *o++ = (uint8_t)(e - dotted);
        memcpy(o, dotted, (size_t)(e - dotted)); o += e - dotted;
        dotted = (*e == '.') ? e + 1 : e;
    }
    *o++ = 0;
    return o;
}
static uint8_t *md_w16(uint8_t *o, uint16_t v) { *o++ = (uint8_t)(v >> 8); *o++ = (uint8_t)v; return o; }
/* zaznam: jmeno, typ, trida IN + cache-flush, TTL 120 s; vraci ukazatel na RDLENGTH (doplni md_end_rr) */
static uint8_t *md_rr(uint8_t *o, const char *name, uint16_t type, int flush)
{
    o = md_w_name(o, name); o = md_w16(o, type); o = md_w16(o, (uint16_t)(flush ? 0x8001u : 0x0001u));
    *o++ = 0; *o++ = 0; *o++ = 0; *o++ = 120;
    return o;   /* RDLENGTH (2 B) nasleduje, viz md_rdata */
}
static uint8_t *md_rdata_begin(uint8_t *o, uint8_t **len_at) { *len_at = o; return o + 2; }
static void     md_rdata_end(uint8_t *len_at, uint8_t *o) { uint16_t n = (uint16_t)(o - len_at - 2); len_at[0] = (uint8_t)(n >> 8); len_at[1] = (uint8_t)n; }
static void md_inst_name(char *out, size_t cap, const md_svc_t *sv) { snprintf(out, cap, "%s.%s.local", MD_INST, sv->type); }

static uint8_t *md_add_a(uint8_t *o, uint32_t ip)
{
    uint8_t *la; o = md_rr(o, MDNS_HOST ".local", 1, 1); o = md_rdata_begin(o, &la);
    memcpy(o, &ip, 4); o += 4; md_rdata_end(la, o); return o;
}
static uint8_t *md_add_srv_txt(uint8_t *o, const md_svc_t *sv, int want_srv, int want_txt, unsigned *cnt)
{
    char inst[48]; uint8_t *la; md_inst_name(inst, sizeof inst, sv);
    if (want_srv) {
        o = md_rr(o, inst, 33, 1); o = md_rdata_begin(o, &la);
        o = md_w16(o, 0); o = md_w16(o, 0); o = md_w16(o, sv->port); o = md_w_name(o, MDNS_HOST ".local"); md_rdata_end(la, o); (*cnt)++;
    }
    if (want_txt) {
        o = md_rr(o, inst, 16, 1); o = md_rdata_begin(o, &la);
        unsigned nt = 0;
        for (unsigned i = 0; i < 4 && sv->txt[i]; i++) { size_t l = strlen(sv->txt[i]); *o++ = (uint8_t)l; memcpy(o, sv->txt[i], l); o += l; nt++; }
        if (nt == 0) *o++ = 0;
        md_rdata_end(la, o); (*cnt)++;
    }
    return o;
}

static void mdns_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *addr, u16_t port)
{
    (void)arg; (void)addr; (void)port;
    if (p == NULL) return;
    uint8_t buf[256];
    u16_t n = (p->tot_len < sizeof buf) ? p->tot_len : (u16_t)sizeof buf;
    pbuf_copy_partial(p, buf, n, 0);
    pbuf_free(p);
    if (n < 12) return;
    if ((buf[2] << 8 | buf[3]) & 0x8000) return;                /* odpoved, ne dotaz */
    if (((buf[4] << 8) | buf[5]) == 0) return;

    /* prvni otazka: QNAME -> maly dotted retezec */
    char name[64]; size_t nl = 0;
    const uint8_t *q = buf + 12, *end = buf + n;
    for (;;) {
        if (q >= end) return;
        uint8_t l = *q++;
        if (l == 0) break;
        if (l & 0xC0u) return;                                  /* komprese v dotazu: nepodporujeme */
        if (q + l > end || nl + l + 2 >= sizeof name) return;
        if (nl) name[nl++] = '.';
        for (uint8_t k = 0; k < l; k++) { char c = (char)q[k]; if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a'); name[nl++] = c; }
        q += l;
    }
    name[nl] = '\0';
    if (q + 4 > end) return;
    uint16_t qtype = (uint16_t)((q[0] << 8) | q[1]);
    uint16_t qclass = (uint16_t)(((q[2] << 8) | q[3]) & 0x7FFFu);
    if (qclass != 1u && qclass != 255u) return;

    /* strop tempa: 250 ms (F-0061) */
    {
        static uint32_t s_mdns_next_ms;
        uint32_t now = HAL_GetTick();
        if (s_mdns_next_ms != 0u && (int32_t)(now - s_mdns_next_ms) < 0) return;
        s_mdns_next_ms = now + 250u;
        if (s_mdns_next_ms == 0u) s_mdns_next_ms = 1u;
    }
    uint32_t ip = netif_ip4_addr(&s_netif)->addr;
    if (ip == 0u) return;

    uint8_t *o = s_md_tx + 12, *la;
    unsigned an = 0, ar = 0;
    const int any = (qtype == 255u);
    if (strcmp(name, MDNS_HOST ".local") == 0) {
        if (qtype != 1u && !any) return;
        o = md_add_a(o, ip); an = 1;
    } else if (strcmp(name, "_services._dns-sd._udp.local") == 0) {
        if (qtype != 12u && !any) return;
        for (unsigned i = 0; i < 3; i++) {
            char t[40]; snprintf(t, sizeof t, "%s.local", MD_SVC[i].type);
            o = md_rr(o, "_services._dns-sd._udp.local", 12, 0); o = md_rdata_begin(o, &la); o = md_w_name(o, t); md_rdata_end(la, o); an++;
        }
    } else {
        int hit = -1, is_type = 0;
        for (unsigned i = 0; i < 3 && hit < 0; i++) {
            char t[48];
            snprintf(t, sizeof t, "%s.local", MD_SVC[i].type);
            if (strcmp(name, t) == 0) { hit = (int)i; is_type = 1; break; }
            snprintf(t, sizeof t, "%s.%s.local", MD_INST, MD_SVC[i].type);
            if (strcmp(name, t) == 0) { hit = (int)i; break; }
        }
        if (hit < 0) return;
        const md_svc_t *sv = &MD_SVC[hit];
        if (is_type) {
            if (qtype != 12u && !any) return;
            char inst[48]; md_inst_name(inst, sizeof inst, sv);
            char t[40]; snprintf(t, sizeof t, "%s.local", sv->type);
            o = md_rr(o, t, 12, 0); o = md_rdata_begin(o, &la); o = md_w_name(o, inst); md_rdata_end(la, o); an = 1;
            o = md_add_srv_txt(o, sv, 1, 1, &ar);
            o = md_add_a(o, ip); ar++;
        } else {
            if (qtype != 33u && qtype != 16u && !any) return;
            o = md_add_srv_txt(o, sv, qtype == 33u || any, qtype == 16u || any, &an);
            o = md_add_a(o, ip); ar++;
        }
    }
    memset(s_md_tx, 0, 12);
    s_md_tx[2] = 0x84;                                           /* odpoved + autoritativni */
    s_md_tx[7] = (uint8_t)an; s_md_tx[11] = (uint8_t)ar;
    struct pbuf *out = pbuf_alloc(PBUF_TRANSPORT, (u16_t)(o - s_md_tx), PBUF_RAM);
    if (out == NULL) return;
    memcpy(out->payload, s_md_tx, (size_t)(o - s_md_tx));
    ip_addr_t mc; IP_ADDR4(&mc, 224, 0, 0, 251);
    (void)udp_sendto(pcb, out, &mc, 5353);
    pbuf_free(out);
}

/* Vstup do multicast skupiny (idempotentni; volat pri UP). MAC filtr se nastavuje
 * jednou v initu (PassAllMulticast). */
static void mdns_join(void)
{
    if (s_mdns == NULL || s_mdns_joined) return;
    ip_addr_t mc; IP_ADDR4(&mc, 224, 0, 0, 251);
    if (igmp_joingroup_netif(&s_netif, ip_2_ip4(&mc)) == ERR_OK) s_mdns_joined = 1u;
}

/* ── Callback zmeny linky: DHCP se startuje AZ pri UP a zastavuje pri DOWN.
 * Bez toho by DHCP klient posilal DISCOVER do odpojeneho kabelu a po pripojeni
 * cekal na svuj backoff (lwIP zvedá interval az na desitky sekund). */
static uint8_t s_use_static;
static ip4_addr_t s_st_ip, s_st_mask, s_st_gw;

uint32_t lwip_app_ip(void) { return s_if_ok ? netif_ip4_addr(&s_netif)->addr : 0u; }

void lwip_app_set_static(int en, uint32_t ip, uint32_t mask, uint32_t gw)
{
    if (!s_if_ok) return;
    if (en) {
        if (s_use_static && s_st_ip.addr == ip && s_st_mask.addr == mask && s_st_gw.addr == gw) return;
        s_st_ip.addr = ip; s_st_mask.addr = mask; s_st_gw.addr = gw;
        s_use_static = 1u;
        dhcp_stop(&s_netif);
        if (netif_is_link_up(&s_netif)) netif_set_addr(&s_netif, &s_st_ip, &s_st_mask, &s_st_gw);
    } else if (s_use_static) {
        s_use_static = 0u;
        netif_set_addr(&s_netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
        if (netif_is_link_up(&s_netif)) dhcp_start(&s_netif);
    }
}

static void link_changed(struct netif *netif)
{
    if (netif_is_link_up(netif)) {
        if (s_use_static) netif_set_addr(netif, &s_st_ip, &s_st_mask, &s_st_gw); else
        dhcp_start(netif);
        mdns_join();            /* v12: (re)vstup do multicast skupiny pro `gpsdo.local` */
    } else {
        dhcp_stop(netif);
        /* Zahod adresu — jinak by UI dal ukazovalo IP, kterou uz nemame. */
        netif_set_addr(netif, IP4_ADDR_ANY4, IP4_ADDR_ANY4, IP4_ADDR_ANY4);
        s_mdns_joined = 0u;     /* pri dalsim UP se pripojime znovu */
    }
}

void lwip_app_init(void)
{
    ip4_addr_t any;
    ip4_addr_set_zero(&any);        /* vse z DHCP */

    lwip_init();

    /* `ethernet_input` = vstupni bod pro ethernetove ramce (NO_SYS varianta). */
    if (netif_add(&s_netif, &any, &any, &any, NULL, &ethernetif_init, &ethernet_input) == NULL) {
        return;                     /* degradovane: bez rozhrani, CM4 bezi dal */
    }
    netif_set_default(&s_netif);
    netif_set_link_callback(&s_netif, link_changed);

    /* SCPI/TCP 5025 (F6/W3): naslouchat muze uz ted — `tcp_bind/listen` je cistě
     * stavova operace lwIP stacku, ETH hardware ani link nepotrebuje. Spojeni proste
     * nikdo nenaváže, dokud nebude IP (DHCP) a funkcni driver, ale server je pripraven
     * hned, ne az po prvnim uspesnem DHCP. */
    scpi_tcp_init();
    httpd_min_init();   /* HTTP port 80 (W4) — stejny duvod: pripraveny hned, nezavisi na linku */

    /* `gState` je RESET jen kdyz MX_ETH_Init neproslo — presne ten pripad, kdy
     * `low_level_init` skoncil pred registraci IO callbacku PHY driveru. */
    s_if_ok = (heth.gState != HAL_ETH_STATE_RESET) ? 1u : 0u;
    if (!s_if_ok) {
        ipc_cm4_set_net(0u, 0u, 0u, 0u);   /* at CM7 vi, ze sit nejede (a proc, viz eth_init_ok) */
        return;
    }

    /* v12 (#2): mDNS — MAC musi prijmout multicast (jinak 224.0.0.251 spadne uz na
     * filtru), pak UDP pcb na 5353. Vstup do skupiny az pri link UP (mdns_join).
     * ⚠️ Vse best-effort: kdyz kterykoli krok selze, CM4 bezi dal bez mDNS. */
    {
        ETH_MACFilterConfigTypeDef fc = {0};
        if (HAL_ETH_GetMACFilterConfig(&heth, &fc) == HAL_OK) {
            fc.PassAllMulticast = ENABLE;
            (void)HAL_ETH_SetMACFilterConfig(&heth, &fc);
        }
        s_mdns = udp_new_ip_type(IPADDR_TYPE_V4);
        if (s_mdns != NULL) {
            if (udp_bind(s_mdns, IP4_ADDR_ANY, 5353) == ERR_OK) {
                udp_recv(s_mdns, mdns_recv, NULL);
            } else { udp_remove(s_mdns); s_mdns = NULL; }
        }
    }

    /* `ethernetif_init` uz zavolal `ethernet_link_check_state`, takze kdyz byl
     * kabel v pri startu, je link uz UP — a callback se tim padem NEspusti.
     * Dorovnej to rucne, jinak by DHCP nikdy nezacalo. */
    if (netif_is_link_up(&s_netif)) {
        if (!s_use_static) dhcp_start(&s_netif);
        mdns_join();
    }
    s_link_next_ms = HAL_GetTick() + LINK_CHECK_MS;
}

/* Rychlost/duplex se ctou z MAC konfigurace (nastavil ji `ethernet_link_check_state`
 * podle vyjednani PHY) — nemusime tak sahat do vnitrku ethernetif.c. */
static void publish_state(void)
{
    uint8_t  link = netif_is_link_up(&s_netif) ? 1u : 0u;
    uint8_t  speed = 0u, duplex = 0u;
    uint32_t ip = 0u;

    if (link) {
        ETH_MACConfigTypeDef c = {0};
        if (HAL_ETH_GetMACConfig(&heth, &c) == HAL_OK) {
            speed  = (c.Speed == ETH_SPEED_100M) ? 100u : 10u;
            duplex = (c.DuplexMode == ETH_FULLDUPLEX_MODE) ? 1u : 0u;
        }
        /* lwIP drzi adresu v sitovem poradi bajtu -> na ARM (little-endian) je
         * bajt0 uz prvni oktet, coz je presne format `net_ip` v IPC. */
        ip = netif_ip4_addr(&s_netif)->addr;
    }

    if (link != s_pub_link || speed != s_pub_speed ||
        duplex != s_pub_duplex || ip != s_pub_ip) {
        ipc_cm4_set_net(link, speed, duplex, ip);
        s_pub_link = link; s_pub_speed = speed; s_pub_duplex = duplex; s_pub_ip = ip;
    }
}

/* ══ Ping brany (v38, okno SIT > DIAGNOSTIKA) ════════════════════════════════════════════════════════════════════════════════
 * Kazdych 10 s ICMP echo na branu z DHCP (raw lwIP, LWIP_RAW). Odezva -> `ping_rtt_ms` (rozliseni 1 ms, HAL tick), bez odezvy do
 * 2 s -> 0xFFFF. Ztraty = `ping_sent - ping_ok`. Odlisi "linka je, ale sit nefunguje" od vypadku linky. Prijem: raw pcb dostane
 * KAZDY ICMP paket drive nez icmp_input; sezere jen svou odpoved (ICMP_ER + nase id + posledni seq), ostatni vrati lwIP (0). */
#include "lwip/raw.h"
#include "lwip/icmp.h"
#include "lwip/inet_chksum.h"
#include "lwip/prot/ip4.h"

#define PING_ID         0x4750u          /* "GP" */
#define PING_PERIOD_MS  10000u
#define PING_TMO_MS     2000u
#define PING_DATA       16u

static struct raw_pcb *s_png;
static uint16_t s_png_seq;
static uint32_t s_png_t0, s_png_last;
static uint8_t  s_png_wait;

static u8_t png_recv(void *arg, struct raw_pcb *pcb, struct pbuf *p, const ip_addr_t *addr)
{
    (void)arg; (void)pcb; (void)addr;
    if (p->tot_len >= (PBUF_IP_HLEN + sizeof(struct icmp_echo_hdr)) && p->len >= PBUF_IP_HLEN) {
        const struct ip_hdr *ih = (const struct ip_hdr *)p->payload;
        const u16_t hl = (u16_t)(IPH_HL(ih) * 4u);
        if (p->len >= hl + sizeof(struct icmp_echo_hdr)) {
            const struct icmp_echo_hdr *e = (const struct icmp_echo_hdr *)((const u8_t *)p->payload + hl);
            if (e->type == ICMP_ER && e->id == PING_ID && e->seqno == lwip_htons(s_png_seq)) {
                if (s_png_wait) {
                    const uint32_t rtt = HAL_GetTick() - s_png_t0;
                    g_ipc.eth.ping_rtt_ms = (uint16_t)(rtt < 0xFFFEu ? rtt : 0xFFFEu);
                    g_ipc.eth.ping_ok++;
                    s_png_wait = 0u;
                }
                pbuf_free(p);
                return 1;                                   /* nase odpoved: spotrebovana */
            }
        }
    }
    return 0;
}

static void ping_tick(uint32_t now)
{
    if (s_png_wait && (now - s_png_t0) > PING_TMO_MS) { s_png_wait = 0u; g_ipc.eth.ping_rtt_ms = 0xFFFFu; }
    const ip4_addr_t *gw = netif_ip4_gw(&s_netif);
    if (!netif_is_link_up(&s_netif) || ip4_addr_isany_val(*netif_ip4_addr(&s_netif)) || ip4_addr_isany(gw)) return;
    if (s_png_last && (now - s_png_last) < PING_PERIOD_MS) return;
    if (s_png == NULL) {
        s_png = raw_new(IP_PROTO_ICMP);
        if (s_png == NULL) return;
        raw_recv(s_png, png_recv, NULL);
        raw_bind(s_png, IP_ADDR_ANY);
    }
    s_png_last = now ? now : 1u;
    struct pbuf *p = pbuf_alloc(PBUF_IP, (u16_t)(sizeof(struct icmp_echo_hdr) + PING_DATA), PBUF_RAM);
    if (p == NULL) return;
    struct icmp_echo_hdr *e = (struct icmp_echo_hdr *)p->payload;
    ICMPH_TYPE_SET(e, ICMP_ECHO);
    ICMPH_CODE_SET(e, 0);
    e->chksum = 0;
    e->id = PING_ID;
    e->seqno = lwip_htons(++s_png_seq);
    for (u16_t i = 0; i < PING_DATA; i++) ((u8_t *)e)[sizeof(struct icmp_echo_hdr) + i] = (u8_t)i;
    e->chksum = inet_chksum(e, (u16_t)(sizeof(struct icmp_echo_hdr) + PING_DATA));
    ip_addr_t dst;
    ip_addr_copy_from_ip4(dst, *gw);
    if (raw_sendto(s_png, p, &dst) == ERR_OK) {
        s_png_t0 = HAL_GetTick();
        s_png_wait = 1u;
        g_ipc.eth.ping_sent++;
    }
    pbuf_free(p);
}

void lwip_app_process(void)
{
    uint32_t now;

    /* ETH nenabehlo -> nic nedelej. Viz `s_if_ok` (jinak HardFault v LAN8742_GetLinkState). */
    if (!s_if_ok) return;

    now = HAL_GetTick();

    /* 1) Vyber prijate ramce (zero-copy, pbuf z RX poolu v SRAM3). */
    ethernetif_input(&s_netif);

    /* 2) lwIP timery — tady bezi DHCP stavovy automat, ARP a TCP retransmise. */
    sys_check_timeouts();

    /* 3) Stav linky (kabel ven/dovnitr) + publikace do CM7. */
    if ((int32_t)(now - s_link_next_ms) >= 0) {
        s_link_next_ms = now + LINK_CHECK_MS;
        ethernet_link_check_state(&s_netif);
        publish_state();
        ping_tick(now);
    }
}

/* ⚠️ `lwip_app_has_ip()` / `lwip_app_ip()` ODSTRANENY (revize 2026-08-26): nikdo
 * je nikdy nevolal. Stav linky i adresa se ven dostavaji `publish_state()` ->
 * `ipc_cm4_set_net()` do IPC, odkud je cte CM7 (System Health, UART `status`)
 * i web. Druha cesta ke stejnemu udaji by se jen mohla rozejit. */

/* ══ Webhook alarmu pres sit (TODO #249, v0.41.0) ═══════════════════════════════════════════════════════════════════════════
 * CM4 vidi ve snapshotu (5 Hz) pocitadla alarmu z CM7 (`alarm_*`); kdyz nektere vzroste a webhook je zapnuty (IPC blok `push`,
 * nastavuje CM7 prikazem `alarmpush`), posle HTTP POST s JSON na IPv4:port/cesta (alarm_push.h). NEBLOKUJE: raw lwIP TCP, kazdy
 * krok je callback nebo kratky `tick`. Jedno spojeni najednou, nejvyse jedna udalost v letu, ostatni cekaji v bitove masce.
 *   - Pokus: connect -> POST -> prvni radek odpovedi "HTTP/1.x 2xx" = OK. Spojeni se po odpovedi ZRUSI (tcp_abort = RST) a nezavira
 *     se pres FIN: aktivni zavreni by nechalo pcb ~120 s v TIME_WAIT a vycerpalo by 10 PCB v poolu (http 5 + scpi 4 + tento).
 *   - Chyba/timeout (4 s) -> do 3 pokusu po 5 s, pak udalost zahozena (`failed`++), aby zavesena cilova adresa neblokovala vse.
 *   - Prvni snapshot po startu jen nastavi vychozi hodnoty pocitadel (zadna lavina po restartu); pokles pocitadla (restart CM7)
 *     znamena nove vychozi hodnoty, ne udalost. Pocitadla ve snapshotu jsou uint16 saturovana, rozdil se pocita modulo 2^16.
 *   - Vysledky jsou v g_ipc.push (sent/failed/last/pending), cte je CM7 (`alarmpush`). */
#include "lwip/tcp.h"
#include "../../../CM7/Core/Inc/alarm_push.h"

#define APUSH_TMO_MS     4000u
#define APUSH_RETRY_MS   5000u
#define APUSH_TRIES      3u
#define APUSH_EV_REAL    6u            /* pocitadla ve snapshotu: fpga, gps, limit, vbat, ocxo, adev */

static struct tcp_pcb *s_ap_pcb;
static uint8_t   s_ap_busy;            /* 1 = spojeni ve vzduchu */
static uint8_t   s_ap_ev;              /* udalost ve vzduchu */
static uint8_t   s_ap_tries;
static uint8_t   s_ap_base;            /* 1 = vychozi hodnoty pocitadel nactene */
static uint16_t  s_ap_pending;
static uint8_t   s_ap_cm7_prev;        /* 1 = CM7 zil v minulem ticku */
static uint8_t   s_ap_cm7_down_sent;   /* 1 = "cm7_stalled" bylo (alespon) zarazeno -> po obnove posli "cm7_recovered" */
static uint16_t  s_ap_cm7_cnt;
static uint16_t  s_ap_last[APUSH_EV_REAL];
static uint16_t  s_ap_cnt[APUSH_EV_N];
static uint16_t  s_ap_test_seen;
/* v0.43.3 (L-0254): odstup dalsiho pokusu jako "od kdy + jak dlouho" (uplynuly cas bez znamenka). Drive `next_ms` a
 * `(int32_t)(now - next) >= 0`: alarm prisly > 24,8 d po poslednim pokusu cekal az ~24,8 d. */
static uint32_t  s_ap_t0, s_ap_wait_from, s_ap_wait_ms;
static char      s_ap_req[320];
static int       s_ap_len;
static uint16_t  s_ap_sent, s_ap_failed;

static void ap_publish(uint8_t last)
{
    g_ipc.push.sent    = s_ap_sent;
    g_ipc.push.failed  = s_ap_failed;
    g_ipc.push.pending = s_ap_pending;
    if (last) { g_ipc.push.last = last; g_ipc.push.last_ms = HAL_GetTick(); }
}

/* tcp_abort() zavola u pcb i err callback (ERR_ABRT). Proto se callbacky nejdriv odregistruji, jinak by se vysledek zapocital
 * dvakrat (jednou z err callbacku, podruhe z volajiciho). */
static void ap_kill(struct tcp_pcb *pcb)
{
    tcp_err(pcb, NULL); tcp_recv(pcb, NULL); tcp_sent(pcb, NULL); tcp_poll(pcb, NULL, 0);
    tcp_abort(pcb);
}

/* Konec pokusu o udalost `s_ap_ev` s vysledkem `res` (spojeni uz je zruseno/zavrene volajicim). */
static void ap_finish(uint8_t res)
{
    s_ap_pcb = NULL;
    s_ap_busy = 0u;
    if (res == APUSH_RES_OK) {
        s_ap_pending &= (uint16_t)~(1u << s_ap_ev);
        s_ap_sent++;
        s_ap_tries = 0u;
        s_ap_wait_from = HAL_GetTick(); s_ap_wait_ms = 0u;  /* dalsi cekajici udalost hned */
    } else {
        if (++s_ap_tries >= APUSH_TRIES) {                  /* vycerpano -> zahodit, nezdrzovat dalsi */
            s_ap_pending &= (uint16_t)~(1u << s_ap_ev);
            s_ap_failed++;
            s_ap_tries = 0u;
        }
        s_ap_wait_from = HAL_GetTick(); s_ap_wait_ms = APUSH_RETRY_MS;
    }
    ap_publish(res);
}

static void ap_err_cb(void *arg, err_t err)
{
    (void)arg; (void)err;
    /* lwIP pcb uz uvolnil (reset, odmitnuti): NESAHAT na nej. */
    ap_finish(APUSH_RES_CONNECT);
}

static err_t ap_recv_cb(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    (void)arg;
    if (p == NULL) {                                   /* protistrana zavrela bez (uplne) odpovedi */
        ap_kill(pcb);
        ap_finish(APUSH_RES_HTTP);
        return ERR_ABRT;
    }
    if (err != ERR_OK) { pbuf_free(p); return err; }
    /* "HTTP/1.x 2xx": minimalne 12 znaku v prvnim pbuf (odpoved na webhook je kratka; jinak se bere jako chyba HTTP) */
    uint8_t res = APUSH_RES_HTTP;
    if (p->len >= 12u) {
        const char *s = (const char *)p->payload;
        if (s[0] == 'H' && s[1] == 'T' && s[2] == 'T' && s[3] == 'P' && s[4] == '/' && s[9] == '2') res = APUSH_RES_OK;
    }
    pbuf_free(p);
    ap_kill(pcb);                                    /* viz hlavicka bloku: bez TIME_WAIT */
    ap_finish(res);
    return ERR_ABRT;
}

static err_t ap_connected_cb(void *arg, struct tcp_pcb *pcb, err_t err)
{
    (void)arg;
    if (err != ERR_OK) { ap_kill(pcb); ap_finish(APUSH_RES_CONNECT); return ERR_ABRT; }
    tcp_recv(pcb, ap_recv_cb);
    if (tcp_write(pcb, s_ap_req, (u16_t)s_ap_len, TCP_WRITE_FLAG_COPY) != ERR_OK || tcp_output(pcb) != ERR_OK) {
        ap_kill(pcb);
        ap_finish(APUSH_RES_MEM);
        return ERR_ABRT;
    }
    return ERR_OK;
}

/* Spusti odeslani udalosti `ev` (volat jen kdyz !s_ap_busy). */
static void ap_start(unsigned ev, const uint8_t ip[4], uint16_t port, const char *path, uint32_t uptime_s)
{
    s_ap_len = apush_build_request(s_ap_req, sizeof s_ap_req, ip, port, path, ev, s_ap_cnt[ev], uptime_s);
    s_ap_ev = (uint8_t)ev;
    if (s_ap_len < 0) { ap_finish(APUSH_RES_MEM); return; }
    struct tcp_pcb *pcb = tcp_new();
    if (pcb == NULL) { ap_finish(APUSH_RES_MEM); return; }
    ip_addr_t dst;
    IP4_ADDR(&dst, ip[0], ip[1], ip[2], ip[3]);
    tcp_err(pcb, ap_err_cb);
    s_ap_pcb = pcb;
    s_ap_busy = 1u;
    s_ap_t0 = HAL_GetTick();
    if (tcp_connect(pcb, &dst, port, ap_connected_cb) != ERR_OK) {
        s_ap_busy = 0u;
        ap_kill(pcb);
        ap_finish(APUSH_RES_MEM);
    }
}

/* Vola main.c z POMALE casti smycky (5 Hz) s platnym snapshotem. */
/* `snap` = NULL, kdyz CM7 nepublikuje (zamrzl / jeste nenabehl): pocitadla alarmu se pak nevyhodnocuji, ale hlidac CM7 ano. */
void lwip_app_push_tick(const ipc_snapshot_t *snap, uint32_t now)
{
    /* nastaveni ze sdileneho bloku (seqlock CM7, omezeny pocet pokusu) */
    uint8_t en = 0u, ip[4] = {0}, cfg_ok = 0u; uint16_t port = 80u, test_seq = 0u; char path[APUSH_PATH_MAX];
    for (int tr = 0; tr < 4; tr++) {
        uint32_t g1 = g_ipc.push.gen;
        if (g1 & 1u) continue;
        __DMB();
        en = g_ipc.push.en; port = g_ipc.push.port; test_seq = g_ipc.push.test_seq;
        for (int i = 0; i < 4; i++) ip[i] = g_ipc.push.ip[i];
        for (unsigned i = 0; i < APUSH_PATH_MAX; i++) path[i] = g_ipc.push.path[i];
        __DMB();
        if (g_ipc.push.gen == g1) { cfg_ok = 1u; break; }
    }
    if (!cfg_ok) return;
    path[APUSH_PATH_MAX - 1u] = '\0';

    /* hlidac CM7 (TODO #250): hrany "snapshot publikuje" -> "nepublikuje" a zpet. Prvni zivy CM7 po startu se NEhlasi
     * (s_ap_cm7_prev startuje na 0 a "cm7_recovered" se posila jen po drive zarazenem "cm7_stalled"). */
    {   int e = apush_cm7_edge(&s_ap_cm7_prev, &s_ap_cm7_down_sent, snap ? 1u : 0u);
        if (e == APUSH_EV_CM7_STALL) {
            s_ap_cm7_cnt++;
            if (en) { s_ap_pending |= (uint16_t)(1u << APUSH_EV_CM7_STALL); s_ap_cnt[APUSH_EV_CM7_STALL] = s_ap_cm7_cnt; }
        } else if (e == APUSH_EV_CM7_OK) {
            s_ap_pending &= (uint16_t)~(1u << APUSH_EV_CM7_STALL);       /* stihl se obnovit driv, nez se zprava odeslala */
            if (en) { s_ap_pending |= (uint16_t)(1u << APUSH_EV_CM7_OK); s_ap_cnt[APUSH_EV_CM7_OK] = s_ap_cm7_cnt; }
        }
    }

    /* hrany pocitadel alarmu */
    if (snap) {
    const uint16_t cur[APUSH_EV_REAL] = { snap->alarm_fpga_lost, snap->alarm_gps_lost, snap->alarm_limit_fail,
                                          snap->alarm_vbat, snap->alarm_ocxo, snap->alarm_adev };
    if (!s_ap_base) {
        for (unsigned i = 0; i < APUSH_EV_REAL; i++) s_ap_last[i] = cur[i];
        s_ap_test_seen = test_seq;
        s_ap_base = 1u;
    } else {
        for (unsigned i = 0; i < APUSH_EV_REAL; i++) {
            uint16_t d = (uint16_t)(cur[i] - s_ap_last[i]);
            if (d != 0u && d < 0x8000u && en) { s_ap_pending |= (uint16_t)(1u << i); s_ap_cnt[i] = cur[i]; }
            s_ap_last[i] = cur[i];                    /* pokles = restart CM7 -> nove vychozi hodnoty */
        }
        if (test_seq != s_ap_test_seen) {
            s_ap_test_seen = test_seq;
            s_ap_pending |= (uint16_t)(1u << APUSH_EV_TEST); s_ap_cnt[APUSH_EV_TEST] = test_seq;
        }
    }
    }   /* if (snap) */
    if (!en) s_ap_pending &= (uint16_t)(1u << APUSH_EV_TEST);    /* vypnuto: cekajici alarmy pryc, testovaci ev zustane */

    /* timeout rozdelaneho spojeni */
    if (s_ap_busy && (int32_t)(now - s_ap_t0) > (int32_t)APUSH_TMO_MS) {
        if (s_ap_pcb) ap_kill(s_ap_pcb);
        ap_finish(APUSH_RES_TIMEOUT);
    }

    /* dalsi udalost */
    if (!s_ap_busy && s_ap_pending && (uint32_t)(now - s_ap_wait_from) >= s_ap_wait_ms) {
        int valid = (ip[0] | ip[1] | ip[2] | ip[3]) != 0u && port != 0u && path[0] == '/';
        if (!netif_is_link_up(&s_netif) || ip4_addr_isany_val(*netif_ip4_addr(&s_netif))) {
            ap_publish(APUSH_RES_NONET);
            s_ap_wait_from = now; s_ap_wait_ms = APUSH_RETRY_MS;
        } else if (valid) {
            unsigned ev = 0u;
            while (ev < APUSH_EV_N && !(s_ap_pending & (1u << ev))) ev++;
            if (ev < APUSH_EV_N) ap_start(ev, ip, port, path, now / 1000u);
        } else {
            s_ap_pending = 0u;                         /* neplatny cil: nic neposilat */
        }
    }
    ap_publish(0u);
}
