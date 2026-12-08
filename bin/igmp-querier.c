/**
 * @file   igmp-querier.c
 * @brief   Act as IGMP querier on the instrument LAN.
 * @date    2026-12-08
 * @author  David Hale <dhale@caltech.edu>
 * @details The switch forwards a multicast group only to ports that have
 *          reported membership, and forgets a port minutes later unless a
 *          querier keeps asking. Without a querier on the LAN, IMAGE_COMPLETE
 *          and IMAGE_AVAILABLE stop reaching listeners shortly after they
 *          join. This sends an IGMPv2 general query every INTERVAL seconds;
 *          the listeners answer it, and the switch keeps forwarding to them.
 *          A raw socket needs CAP_NET_RAW, which the unit grants.
 *
 *            igmp-querier IFACE
 *
 */

#include <arpa/inet.h>
#include <errno.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define INTERVAL 60       // seconds between queries
#define MAX_RESP 100      // tenths of a second a listener may take to answer
#define ALL_HOSTS "224.0.0.1"

static uint16_t checksum( const uint8_t* b, size_t n ) {
  uint32_t s = 0;
  for ( size_t i = 0; i + 1 < n; i += 2 ) s += ( b[i] << 8 ) | b[i + 1];
  s = ( s >> 16 ) + ( s & 0xFFFF );
  s += s >> 16;
  return ~s & 0xFFFF;
}

int main( int argc, char* argv[] ) {
  if ( argc != 2 ) {
    fprintf( stderr, "usage: igmp-querier IFACE\n" );
    return 1;
  }
  const char* iface = argv[1];

  unsigned int ifindex = if_nametoindex( iface );
  if ( ifindex == 0 ) {
    fprintf( stderr, "igmp-querier: no interface %s\n", iface );
    return 1;
  }

  int sock = socket( AF_INET, SOCK_RAW, IPPROTO_IGMP );
  if ( sock < 0 ) {
    if ( errno == EPERM )
      fprintf( stderr, "igmp-querier: no permission for a raw socket; needs CAP_NET_RAW\n" );
    else
      fprintf( stderr, "igmp-querier: socket failed: %s\n", strerror( errno ) );
    return 1;
  }

  // Interface by index, so the query leaves on IFACE whatever the routing table says.
  struct ip_mreqn mreqn;
  memset( &mreqn, 0, sizeof( mreqn ) );
  mreqn.imr_ifindex = ( int )ifindex;
  unsigned char ttl = 1;
  // Router Alert, which RFC 2236 requires on every IGMPv2 message.
  const unsigned char router_alert[4] = { 0x94, 0x04, 0x00, 0x00 };
  if ( setsockopt( sock, IPPROTO_IP, IP_MULTICAST_IF, &mreqn, sizeof( mreqn ) ) != 0
       || setsockopt( sock, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof( ttl ) ) != 0
       || setsockopt( sock, IPPROTO_IP, IP_OPTIONS, router_alert, sizeof( router_alert ) ) != 0 ) {
    fprintf( stderr, "igmp-querier: setsockopt failed: %s\n", strerror( errno ) );
    return 1;
  }

  // Type 0x11 membership query; group 0.0.0.0 makes it a general query.
  uint8_t query[8] = { 0x11, MAX_RESP, 0, 0, 0, 0, 0, 0 };
  uint16_t sum = checksum( query, sizeof( query ) );
  query[2] = sum >> 8;
  query[3] = sum & 0xFF;

  struct sockaddr_in dst;
  memset( &dst, 0, sizeof( dst ) );
  dst.sin_family = AF_INET;
  inet_pton( AF_INET, ALL_HOSTS, &dst.sin_addr );

  printf( "igmp-querier: querying on %s every %d s\n", iface, INTERVAL );
  fflush( stdout );
  for ( ;; ) {
    if ( sendto( sock, query, sizeof( query ), 0, ( struct sockaddr* )&dst, sizeof( dst ) ) < 0 ) {
      fprintf( stderr, "igmp-querier: send on %s failed: %s\n", iface, strerror( errno ) );
    }
    sleep( INTERVAL );
  }
}
