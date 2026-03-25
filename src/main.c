#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

int main()
{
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

    // Create an empty response
    char header[] = { 
            // Header (12 bytes)
            buffer[0], buffer[1], // Transaction ID
            0x81, 0x80,           // Response flags (NOT 0x01, 0x00!)
            0x00, 0x01,           // Question Count: 1
            0x00, 0x01,           // Answer Count: 1 (NOT 0!)
            0x00, 0x00,           // Authority Count: 0
            0x00, 0x00,           // Additional Count: 0 
        };
    char* response = (char*) malloc(bytesRead);
    memcpy(response, buffer, bytesRead);
    memcpy(response, header, 12 * sizeof(char));

    // Send response
    if (sendto(udpSocket, response, bytesRead, 0, (struct sockaddr*) &clientAddress, sizeof(clientAddress)) == -1)
    {
      perror("Failed to send response");
    }
    free(response);
  }

  close(udpSocket);

  return 0;
}

