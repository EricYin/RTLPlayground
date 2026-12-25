/**
 * \addtogroup uip
 * @{
 */

/**
 * \defgroup uiparp uIP Address Resolution Protocol
 * @{
 *
 * The Address Resolution Protocol ARP is used for mapping between IP
 * addresses and link level addresses such as the Ethernet MAC
 * addresses. ARP uses broadcast queries to ask for the link level
 * address of a known IP address and the host which is configured with
 * the IP address for which the query was meant, will respond with its
 * link level address.
 *
 * \note This ARP implementation only supports Ethernet.
 */
 
/**
 * \file
 * Implementation of the ARP Address Resolution Protocol.
 * \author Adam Dunkels <adam@dunkels.com>
 *
 */

/*
 * Copyright (c) 2001-2003, Adam Dunkels.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. The name of the author may not be used to endorse or promote
 *    products derived from this software without specific prior
 *    written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS
 * OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 * GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
 * SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * This file is part of the uIP TCP/IP stack.
 *
 * $Id: uip_arp.c,v 1.8 2006/06/02 23:36:21 adam Exp $
 *
 */


#include "uip_arp.h"
#include "stddef.h"

#include "../rtl837x_common.h"

#pragma codeseg BANK1
#pragma constseg BANK1

struct arp_hdr_i {
  struct uip_eth_hdr ethhdr;
  struct rtl_tag rtl_tag;
  struct vlan_tag vlan_tag;
  u16_t hwtype;
  u16_t protocol;
  u8_t hwlen;
  u8_t protolen;
  u16_t opcode;
  struct uip_eth_addr shwaddr;
  u16_t sipaddr[2];
  struct uip_eth_addr dhwaddr;
  u16_t dipaddr[2];
};

struct arp_hdr_o {
  struct uip_eth_hdr ethhdr;
  u16_t hwtype;
  u16_t protocol;
  u8_t hwlen;
  u8_t protolen;
  u16_t opcode;
  struct uip_eth_addr shwaddr;
  u16_t sipaddr[2];
  struct uip_eth_addr dhwaddr;
  u16_t dipaddr[2];
};

struct ethip_hdr {
  struct uip_eth_hdr ethhdr;
  /* IP header. */
  u8_t vhl,
    tos,
    len[2],
    ipid[2],
    ipoffset[2],
    ttl,
    proto;
  u16_t ipchksum;
  u16_t srcipaddr[2],
    destipaddr[2];
};

#define ARP_REQUEST 1
#define ARP_REPLY   2

#define ARP_HWTYPE_ETH 1

struct arp_entry {
  u16_t ipaddr[2];
  struct uip_eth_addr ethaddr;
  u8_t time;
};

static __code const struct uip_eth_addr broadcast_ethaddr =
  {{0xff,0xff,0xff,0xff,0xff,0xff}};
static __code const u16_t broadcast_ipaddr[2] = {0xffff,0xffff};

static __xdata struct arp_entry arp_table[UIP_ARPTAB_SIZE];
static __xdata u16_t ipaddr[2];

static __xdata u8_t arptime;

#define BUF   ((__xdata struct arp_hdr_i *)&uip_buf[0])
#define BUF_O ((__xdata struct arp_hdr_o *)&uip_buf[RTL_FRAME_DESC_SIZE])
#define IPBUF ((__xdata struct ethip_hdr *)&uip_buf[RTL_FRAME_DESC_SIZE])
/*-----------------------------------------------------------------------------------*/
/**
 * Initialize the ARP module.
 *
 */
/*-----------------------------------------------------------------------------------*/
void
uip_arp_init(void) __banked
{
  print_string("uip_arp_init called\n");
  for(uint8_t i = 0; i < UIP_ARPTAB_SIZE; ++i) {
    memset(arp_table[i].ipaddr, 0, 4);
  }
}
/*-----------------------------------------------------------------------------------*/
/**
 * Periodic ARP processing function.
 *
 * This function performs periodic timer processing in the ARP module
 * and should be called at regular intervals. The recommended interval
 * is 10 seconds between the calls.
 *
 */
/*-----------------------------------------------------------------------------------*/
void
uip_arp_timer(void) __banked
{
  __xdata struct arp_entry *tabptr;
  
  ++arptime;
  for(uint8_t i = 0; i < UIP_ARPTAB_SIZE; ++i) {
    tabptr = &arp_table[i];
    if((tabptr->ipaddr[0] | tabptr->ipaddr[1]) != 0 &&
       (u8_t)(arptime - tabptr->time) >= UIP_ARP_MAXAGE) {
      memset(tabptr->ipaddr, 0, 4);
    }
  }

}
/*-----------------------------------------------------------------------------------*/
static __xdata struct arp_entry *
arp_lookup(__xdata u16_t *addr)
{
  /* Only the all-zero address marks a free slot. */
  if(addr[0] | addr[1]) {
    for(uint8_t i = 0; i < UIP_ARPTAB_SIZE; ++i) {
      if(uip_ipaddr_cmpx(addr, arp_table[i].ipaddr)) {
        return &arp_table[i];
      }
    }
  }
  return NULL;
}

static void
uip_arp_update(__xdata u16_t * __xdata addr, __xdata struct uip_eth_addr * __xdata ethaddr)
{
  __xdata struct arp_entry *entry;

  if(!(addr[0] | addr[1])) {
    return;
  }
  entry = arp_lookup(addr);
  if(!entry) {
    /* Prefer a free slot, otherwise replace the oldest mapping. */
    uint8_t oldest = 0;
    for(uint8_t i = 0; i < UIP_ARPTAB_SIZE; ++i) {
      if(!(arp_table[i].ipaddr[0] | arp_table[i].ipaddr[1])) {
        oldest = i;
        break;
      }
      if((u8_t)(arptime - arp_table[i].time) > (u8_t)(arptime - arp_table[oldest].time)) {
        oldest = i;
      }
    }
    entry = &arp_table[oldest];
    uip_ipaddr_copy(entry->ipaddr, addr);
  }
  memcpy(entry->ethaddr.addr, ethaddr->addr, 6);
  entry->time = arptime;
}
/*-----------------------------------------------------------------------------------*/
/**
 * ARP processing for incoming IP packets
 *
 * This function should be called by the device driver when an IP
 * packet has been received. The function will check if the address is
 * in the ARP cache, and if so the ARP cache entry will be
 * refreshed. If no ARP cache entry was found, a new one is created.
 *
 * This function expects an IP packet with a prepended Ethernet header
 * in the uip_buf[] buffer, and the length of the packet in the global
 * variable uip_len.
 */
/*-----------------------------------------------------------------------------------*/
void
uip_arp_ipin(void) __banked
{
  /* Only insert/update an entry if the source IP address of the
     incoming IP packet comes from a host on the local network. */
  if(!uip_ipaddr_maskcmp(IPBUF->srcipaddr, uip_hostaddr, uip_netmask) &&
     !(uip_secondary_matches(IPBUF->destipaddr) &&
       uip_ipaddr_maskcmp(IPBUF->srcipaddr, uip_secondary_addr, uip_secondary_mask))) {
    return;
  }
  uip_arp_update(IPBUF->srcipaddr, &(BUF->ethhdr.src));
  
  return;
}
/*-----------------------------------------------------------------------------------*/
/**
 * ARP processing for incoming ARP packets.
 *
 * This function should be called by the device driver when an ARP
 * packet has been received. The function will act differently
 * depending on the ARP packet type: if it is a reply for a request
 * that we previously sent out, the ARP cache will be filled in with
 * the values from the ARP reply. If the incoming ARP packet is an ARP
 * request for our IP address, an ARP reply packet is created and put
 * into the uip_buf[] buffer.
 *
 * When the function returns, the value of the global variable uip_len
 * indicates whether the device driver should send out a packet or
 * not. If uip_len is zero, no packet should be sent. If uip_len is
 * non-zero, it contains the length of the outbound packet that is
 * present in the uip_buf[] buffer.
 *
 * This function expects an ARP packet with a prepended Ethernet
 * header in the uip_buf[] buffer, and the length of the packet in the
 * global variable uip_len.
 */
/*-----------------------------------------------------------------------------------*/
static void
uip_arp_input(__xdata uint8_t learn)
{

  if(uip_len < sizeof(struct arp_hdr_i)) {
    uip_len = 0;
    return;
  }
  uip_len = 0;

  switch(BUF->opcode) {
  case HTONS(ARP_REQUEST):
    /* ARP request. If it asked for our address, we send out a
       reply. */
    if(uip_ipaddr_cmpx(BUF->dipaddr, uip_hostaddr) ||
       (learn && uip_secondary_matches(BUF->dipaddr))) {
      /* First, we register the one who made the request in our ARP
	 table, since it is likely that we will do more communication
	 with this host in the future. */
      if (learn)
        uip_arp_update(BUF->sipaddr, &BUF->shwaddr);
      
      /* The reply opcode is 2. */
      BUF_O->opcode = HTONS(2);

      memcpy(BUF_O->dhwaddr.addr, BUF->shwaddr.addr, 6);
      memcpy(BUF_O->shwaddr.addr, uip_ethaddr.addr, 6);
      memcpy(BUF_O->ethhdr.src.addr, uip_ethaddr.addr, 6);
      memcpy(BUF_O->ethhdr.dest.addr, BUF->dhwaddr.addr, 6);
      
      /* Input and output IP fields overlap in the shared buffer. */
      uip_ipaddr_copy(ipaddr, BUF->dipaddr);
      uip_ipaddr_copy(BUF_O->dipaddr, BUF->sipaddr);
      uip_ipaddr_copy(BUF_O->sipaddr, ipaddr);

      BUF_O->ethhdr.type = HTONS(UIP_ETHTYPE_ARP);
      uip_len = sizeof(struct arp_hdr_o);
    }
    break;
  case HTONS(ARP_REPLY):
    /* ARP reply. We insert or update the ARP table if it was meant
       for us. */
    if(uip_ipaddr_cmpx(BUF->dipaddr, uip_hostaddr) ||
       (learn && uip_secondary_matches(BUF->dipaddr))) {
      if (learn)
        uip_arp_update(BUF->sipaddr, &BUF->shwaddr);
    }
    break;
  }

  return;
}
void uip_arp_arpin(void) __banked
{
  uip_arp_input(1);
}

void uip_arp_service_input(void) __banked
{
  uip_arp_input(0);
}

void uip_arp_dhcp_output(void) __banked
{
  if (uip_ipaddr_cmpc(IPBUF->destipaddr, broadcast_ipaddr))
    memcpyc(IPBUF->ethhdr.dest.addr, broadcast_ethaddr.addr, 6);
  else
    memcpy(IPBUF->ethhdr.dest.addr, uip_buf + 6, 6);
  memcpy(IPBUF->ethhdr.src.addr, uip_ethaddr.addr, 6);
  IPBUF->ethhdr.type = HTONS(UIP_ETHTYPE_IP);
  uip_len += sizeof(struct uip_eth_hdr);
}
/*-----------------------------------------------------------------------------------*/
/* The secondary management address is link-local. For primary traffic
   use the gateway only when one is configured and the peer is off-link. */
static __xdata u16_t *
arp_target(__xdata u16_t *dest)
{
  if((uip_draddr[0] | uip_draddr[1]) &&
     !uip_ipaddr_maskcmp(dest, uip_hostaddr, uip_netmask)) {
    return uip_draddr;
  }
  return dest;
}

uint8_t
uip_arp_has(__xdata u16_t * __xdata dest) __banked
{
  return uip_ipaddr_cmpc(dest, broadcast_ipaddr) || arp_lookup(arp_target(dest)) != NULL;
}

void
uip_arp_out(void) __banked
{
  if(uip_ipaddr_cmpc(IPBUF->destipaddr, broadcast_ipaddr)) {
    memcpyc(IPBUF->ethhdr.dest.addr, broadcast_ethaddr.addr, 6);
  } else {
    __xdata uint8_t secondary = uip_secondary_matches(IPBUF->srcipaddr);
    __xdata u16_t *target = secondary ? IPBUF->destipaddr : arp_target(IPBUF->destipaddr);
    __xdata struct arp_entry *entry = arp_lookup(target);

    if(!entry) {
      /* Save the target before the ARP fields overwrite the IP header. */
      uip_ipaddr_copy(BUF_O->dipaddr, target);
      memset(BUF_O->ethhdr.dest.addr, 0xff, 6);
      memset(BUF_O->dhwaddr.addr, 0x00, 6);
      memcpy(BUF_O->ethhdr.src.addr, uip_ethaddr.addr, 6);
      memcpy(BUF_O->shwaddr.addr, uip_ethaddr.addr, 6);

      if(secondary)
        uip_ipaddr_copy(BUF_O->sipaddr, uip_secondary_addr);
      else
        uip_ipaddr_copy(BUF_O->sipaddr, uip_hostaddr);
      BUF_O->opcode = HTONS(ARP_REQUEST); /* ARP request. */
      BUF_O->hwtype = HTONS(ARP_HWTYPE_ETH);
      BUF_O->protocol = HTONS(UIP_ETHTYPE_IP);
      BUF_O->hwlen = 6;
      BUF_O->protolen = 4;
      BUF_O->ethhdr.type = HTONS(UIP_ETHTYPE_ARP);

      uip_appdata = &uip_buf[UIP_TCPIP_HLEN + UIP_LLH_LEN];
    
      uip_len = sizeof(struct arp_hdr_o);
      return;
    }

    /* Build an ethernet header. */
    memcpy(IPBUF->ethhdr.dest.addr, entry->ethaddr.addr, 6);
  }
  memcpy(IPBUF->ethhdr.src.addr, uip_ethaddr.addr, 6);
  
  IPBUF->ethhdr.type = HTONS(UIP_ETHTYPE_IP);

  uip_len += sizeof(struct uip_eth_hdr);
}
/*-----------------------------------------------------------------------------------*/

/** @} */
/** @} */
