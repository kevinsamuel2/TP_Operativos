#ifndef HANDSHAKES_H_
#define HANDSHAKES_H_

#define OP_HANDSHAKE_CPU 1
#define OP_HANDSHAKE_SWAP 2
#define OP_HANDSHAKE_SCHEDULER 3
#define OP_HANDSHAKE_IO 4
#define OP_HANDSHAKE_STICK 5

// Operaciones
#define OP_CREATE_PROCESS 10
#define OP_GET_INSTRUCTION 11
#define OP_GET_FREE_SPACE 12
#define OP_INFO_SWAP 13
#define OP_READ_BLOCK 14
#define OP_WRITE_BLOCK 15

#define OP_READ_MEMORY_MOCK 16
#define OP_WRITE_MEMORY_MOCK 17
#define OP_CREATE_SEGMENT 18
#define OP_DELETE_SEGMENT 19

#define OP_DISPATCH_PROCESS 20
#define OP_CPU_FINISHED 21
#define OP_CPU_SYSCALL 22
#define OP_CPU_ERROR 23
#define OP_CPU_QUANTUM_EXCEEDED 24

#define OP_COMPACT_MEMORY 25
#define OP_MEMORY_ADDED 26
#define OP_MEMORY_CORRUPTED 27

#define OP_SUSPEND_PROCESS 28
#define OP_DESUSPEND_PROCESS 29

// Kernel Scheduler <-> IO (mismo socket dedicado, valores pueden coincidir con memoria)
#define OP_IO_SLEEP 10
#define OP_IO_STDOUT 11
#define OP_IO_STDIN 12
#define OP_IO_ACK 20
#define OP_IO_STDIN_RESULT 21

// Kernel Scheduler <-> IO
#define OP_IO_SLEEP 10
#define OP_IO_STDOUT 11
#define OP_IO_STDIN 12
#define OP_IO_ACK 20
#define OP_IO_STDIN_RESULT 21

// Resultados de memoria
#define MEM_RESULT_ERROR 0
#define MEM_RESULT_OK 1
#define MEM_RESULT_SIN_ESPACIO 2
#define MEM_RESULT_NECESITA_COMPACTACION 3

// Resultados de SWAP
#define SWAP_RESULT_OK 0
#define SWAP_RESULT_ERROR -1

#endif
