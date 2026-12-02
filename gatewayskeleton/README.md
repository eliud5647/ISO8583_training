# ISO 8583 TCP Gateway Skeleton

A C++17 TCP proxy that accepts concurrent client connections and forwards raw byte streams bidirectionally to an ISO 8583 authorizer without modifying any bytes.

## Dependencies

* Linux / POSIX-compatible environment (tested on Ubuntu / WSL2)
* `g++` with C++17 support (`-std=c++17`) and POSIX threads (`-pthread`)

## Build Instructions

g++ -std=c++17 -pthread -o gateway gatewayskeleton/main.cpp

## How to evoque a program

./gateway <listen_ip:port> <authorizer_ip:port>

## Ownership

1. There is always a listening thread accepting client connections through the TCP sockets
2. Every connection is dispatch to work by its own session
3. In every session there is a socket to conect to the authorizer
4. A poll mannage both sockets and send the information

## Test results

test_p1_authorization (__main__.GatewayCase.test_p1_authorization) ... ok
test_p2_reuse_connection (__main__.GatewayCase.test_p2_reuse_connection) ... ok
test_p3_two_clients (__main__.GatewayCase.test_p3_two_clients) ... ok
test_p4_reconnect (__main__.GatewayCase.test_p4_reconnect) ... ok
test_p5_binary_bytes (__main__.GatewayCase.test_p5_binary_bytes) ... ok

----------------------------------------------------------------------
Ran 5 tests in 1.245s

OK

## Questions

1. Why can one recv() return only part of an ISO 8583 message?
because what recv() do is gather and read the bits on the buffer sent by the client, if the message is sent in part or for any reason is incomplete recv() will read just what arrives.

2. What is the difference between the listening socket and an accepted socket?
The listener socket quick pending of the conection requests and ythe accepted socket is the one incharge of the information exchange in every client session.

3. Why does a successful send() not always mean that all requested bytes were sent?
beacuse send() may send fewer bytes than you ask to send, so you need to loop it and use a byte counter

4. How can the gateway serve several long-lived client connections concurrently?
Dispatching accepting sockets through threads for every client session, while the listener socket keeps listening request in the principal thread.

5. When one authorizer connection fails, what should happen to the other active clients?
Since it is a separte worker, it do not affect other thread beacuase all tem are indeoendent, but inside of the their own session function it is handled by closing the ckient connection and skiping the loop.

## Importar notes

1. This activity is inside of a directory so is needed to move inside the dir by 
`cd gatewayskeleton`