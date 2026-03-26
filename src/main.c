#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <arpa/inet.h>

int main(int argc, char* argv[])
{
  char* ip_str = argv[2];
  char* colon = strchr(argv[2], ':');
  char* port_str = colon + 1;
  *colon = 0;

  struct in_addr resolver_ip;
  inet_pton(AF_INET, ip_str, &resolver_ip);
  uint16_t resolver_port = htons((uint16_t) atoi(port_str));

  int fwd_sock = socket(AF_INET, SOCK_DGRAM, 0);
  struct timeval tv = { .tv_sec = 5, .tv_usec = 0 };
  setsockopt(fwd_sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

  struct sockaddr_in resolver_addr = {
    .sin_family = AF_INET,
    .sin_port = resolver_port,
    .sin_addr = resolver_ip,
  };
  socklen_t resolver_addr_len = sizeof(resolver_addr);

  // Disable output buffering
  setbuf(stdout, NULL);
  setbuf(stderr, NULL);

  int udpSocket, client_addr_len;
  struct sockaddr_in clientAddress;

  udpSocket = socket(AF_INET, SOCK_DGRAM, 0);
  if (udpSocket == -1)
  {
    printf("Socket creation failed: %s...\n", strerror(errno));
    return 1;
  }

  // Since the tester restarts your program quite often, setting REUSE_PORT
  // ensures that we don't run into 'Address already in use' errors
  int reuse = 1;
  if (setsockopt(udpSocket, SOL_SOCKET, SO_REUSEPORT, &reuse, sizeof(reuse)) < 0)
  {
    printf("SO_REUSEPORT failed: %s \n", strerror(errno));
    return 1;
  }

  struct sockaddr_in serv_addr = { .sin_family = AF_INET ,
                   .sin_port = htons(2053),
                   .sin_addr = { htonl(INADDR_ANY) },
  };

  if (bind(udpSocket, (struct sockaddr*) &serv_addr, sizeof(serv_addr)) != 0)
  {
    printf("Bind failed: %s \n", strerror(errno));
    return 1;
  }

  int bytesRead;
  char buffer[512];
  socklen_t clientAddrLen = sizeof(clientAddress);

  while (1)
  {
    // Receive data
    bytesRead = recvfrom(udpSocket, buffer, sizeof(buffer), 0, (struct sockaddr*) &clientAddress, &clientAddrLen);
    if (bytesRead == -1)
    {
      perror("Error receiving data");
      break;
    }

    buffer[bytesRead] = '\0';
    printf("Received %d bytes: %s\n", bytesRead, buffer);

    uint16_t response_flags = ((uint8_t)buffer[2] << 8) | buffer[3];
    response_flags |=
        (1 << 15) |   // QR: Response
        (0 << 11) |   // OPCODE: Standard
        (0 << 10) |   // AA: Authoritative
        (0 << 9)  |   // TC: Not truncated
        (0 << 8)  |   // RD: Recursion desired
        (0 << 7)  |   // RA: Recursion not available
        (0 << 4)  |   // Z: Reserved
        (1 << 2);     // RCODE: No error
    uint8_t rf_high = (response_flags >> 8);
    uint8_t rf_low  = response_flags;

    char header[] = { 
            // Header (12 bytes)
            buffer[0], buffer[1], // Transaction ID
            rf_high, rf_low,      // Response flags
            buffer[4], buffer[5], // Question Count
            buffer[4], buffer[5], // Answer Count
            0x00, 0x00,           // Authority Count: 0
            0x00, 0x00,           // Additional Count: 0 
        };

    char answer_section[] = {
            0xC0, 0x0C,             // Name: pointer to domain at offset 12
            0x00, 0x01,             // TYPE: A record (IPv4 address)
            0x00, 0x01,             // CLASS: Internet
            0x00, 0x00, 0x01, 0x2C, // TTL: 300 seconds
            0x00, 0x04,             // RDLENGTH: 4 bytes
            127, 0, 0, 1            // RDATA: 127.0.0.1 (localhost)
    };

    uint16_t question_count = ntohs(*(uint16_t*) (buffer + 4));

    if (question_count == 1)
    {
      if (sendto(fwd_sock, buffer, bytesRead, 0, (struct sockaddr*) &resolver_addr, sizeof(resolver_addr)) == -1)
      {
        perror("Failed to forward query"); continue;
      }

      char fwd_response[512];
      int fwd_bytes = recvfrom(fwd_sock, fwd_response, sizeof(fwd_response), 0, (struct sockaddr*) &resolver_addr, &resolver_addr_len);

      if (fwd_bytes == -1)
      {
        perror("Failed to receive resolver response"); continue;
      }

      if (sendto(udpSocket, fwd_response, fwd_bytes, 0, (struct sockaddr*) &clientAddress, sizeof(clientAddress)) == -1)
      {
        perror("Failed to relay response to client");
      }
      continue;
    }

    size_t response_size = bytesRead + sizeof(answer_section) * question_count;
    char* response = (char*) malloc(response_size);
    memcpy(response, buffer, bytesRead);
    memcpy(response, header, sizeof(header));
    memcpy(response+bytesRead, answer_section, sizeof(answer_section));
    for (int i = 1; i < question_count; ++i)
    {
      memcpy(response + bytesRead + (i * sizeof(answer_section)), answer_section, sizeof(answer_section));
    }

    // Send response
    if (sendto(udpSocket, response, response_size, 0, (struct sockaddr*) &clientAddress, sizeof(clientAddress)) == -1)
    {
      perror("Failed to send response");
    }
    free(response);
  }

  close(udpSocket);

  return 0;
}

