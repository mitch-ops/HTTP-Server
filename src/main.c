/*
 * Skeleton files for personal server assignment.
 *
 * @author Godmar Back
 * written for CS3214, Spring 2018.
 */

#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include "buffer.h"
#include "hexdump.h"
#include "http.h"
#include "socket.h"
#include "bufio.h"
#include "main.h"
#include <pthread.h>
#include <unistd.h>
#include <sys/time.h>
#include <sys/socket.h>

/* Implement HTML5 fallback.
 * If HTML5 fallback is implemented and activated, the server should
 * treat requests to non-API paths specially.
 * If the requested file is not found, the server will serve /index.html
 * instead; that is, it should treat the request as if it
 * had been for /index.html instead.
 */
bool html5_fallback = false;

// silent_mode. During benchmarking, this will be true
bool silent_mode = false;

// default token expiration time is 1 day
int token_expiration_time = 24 * 60 * 60;

// root from which static files are served
char *server_root;

#define THREAD_POOL_SIZE 1024
#define WORK_QUEUE_SIZE 10000

typedef struct {
    int client_socket;
} work_item_t;

typedef struct {
    work_item_t queue[WORK_QUEUE_SIZE];
    int head;
    int tail;
    int count;
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
    bool shutdown;
} work_queue_t;

static work_queue_t work_queue;
static pthread_t worker_threads[THREAD_POOL_SIZE];

/* Initialize work queue */
static void work_queue_init(work_queue_t *q)
{
    q->head = 0;
    q->tail = 0;
    q->count = 0;
    q->shutdown = false;
    pthread_mutex_init(&q->lock, NULL);
    pthread_cond_init(&q->not_empty, NULL);
    pthread_cond_init(&q->not_full, NULL);
}

/* Add work to queue (blocks if full) */
static bool work_queue_push(work_queue_t *q, int client_socket)
{
    pthread_mutex_lock(&q->lock);
    
    // Wait while queue is full
    while (q->count == WORK_QUEUE_SIZE && !q->shutdown) {
        pthread_cond_wait(&q->not_full, &q->lock);
    }
    
    if (q->shutdown) {
        pthread_mutex_unlock(&q->lock);
        return false;
    }
    
    q->queue[q->tail].client_socket = client_socket;
    q->tail = (q->tail + 1) % WORK_QUEUE_SIZE;
    q->count++;
    
    pthread_cond_signal(&q->not_empty);
    pthread_mutex_unlock(&q->lock);
    return true;
}

/* Get work from queue (blocks if empty) */
static bool work_queue_pop(work_queue_t *q, work_item_t *item)
{
    pthread_mutex_lock(&q->lock);
    
    // Wait while queue is empty
    while (q->count == 0 && !q->shutdown) {
        pthread_cond_wait(&q->not_empty, &q->lock);
    }
    
    if (q->shutdown && q->count == 0) {
        pthread_mutex_unlock(&q->lock);
        return false;
    }
    
    *item = q->queue[q->head];
    q->head = (q->head + 1) % WORK_QUEUE_SIZE;
    q->count--;
    
    pthread_cond_signal(&q->not_full);
    pthread_mutex_unlock(&q->lock);
    return true;
}

/* Worker thread function - same logic as client_thread but pulls from queue */
static void *worker_thread(void *arg)
{
    (void)arg;  // Unused
    
    while (true) {
        work_item_t item;
        if (!work_queue_pop(&work_queue, &item)) {
            break;  // Shutdown
        }

        struct timeval timeout;
        timeout.tv_sec = 5;
        timeout.tv_usec = 0;
        setsockopt(item.client_socket, SOL_SOCKET, SO_RCVTIMEO, 
                   &timeout, sizeof(timeout));

        // Process the connection (same as original client_thread)
        struct bufio *bufio = bufio_create(item.client_socket);
        struct http_client client;
        http_setup_client(&client, bufio);
        
        // Persistent connection
        while (http_handle_transaction(&client)) {
            // Keep serving requests
        }
        
        bufio_close(bufio);
    }
    
    return NULL;
}

/* Initialize thread pool */
static void thread_pool_init(void)
{
    work_queue_init(&work_queue);
    
    for (int i = 0; i < THREAD_POOL_SIZE; i++) {
        if (pthread_create(&worker_threads[i], NULL, worker_thread, NULL) != 0) {
            perror("pthread_create worker");
            exit(EXIT_FAILURE);
        }
    }
}

/* Shutdown thread pool */
static void thread_pool_shutdown(void)
{
    pthread_mutex_lock(&work_queue.lock);
    work_queue.shutdown = true;
    pthread_cond_broadcast(&work_queue.not_empty);
    pthread_mutex_unlock(&work_queue.lock);
    
    for (int i = 0; i < THREAD_POOL_SIZE; i++) {
        pthread_join(worker_threads[i], NULL);
    }
}

static void
server_loop(char *port_string)
{
    // Initialize thread pool before accepting connections
    thread_pool_init();
    
    int accepting_socket = socket_open_bind_listen(port_string, 15820);
    while (accepting_socket != -1) {
        fprintf(stderr, "Waiting for client...\n");
        int client_socket = socket_accept_client(accepting_socket);
        if (client_socket == -1)
            break;
        
        // Add work to queue instead of creating new thread
        if (!work_queue_push(&work_queue, client_socket)) {
            // Queue is shutting down
            close(client_socket);
            break;
        }
    }
    
    thread_pool_shutdown();
}

static void
usage(char * av0)
{
    fprintf(stderr, "Usage: %s -p port [-R rootdir] [-h] [-e seconds]\n"
        "  -p port      port number to bind to\n"
        "  -R rootdir   root directory from which to serve files\n"
        "  -e seconds   expiration time for tokens in seconds\n"
        "  -a           enable HTML5 fallback\n"
        "  -h           display this help\n"
        , av0);
    exit(EXIT_FAILURE);
}

int
main(int ac, char *av[])
{
    int opt;
    char *port_string = NULL;
    while ((opt = getopt(ac, av, "ahp:R:se:")) != -1) {
        switch (opt) {
            case 'a':
                html5_fallback = true;
                break;

            case 'p':
                port_string = optarg;
                break;

            case 'e':
                token_expiration_time = atoi(optarg);
                fprintf(stderr, "token expiration time is %d\n", token_expiration_time);
                break;

            case 's':
                silent_mode = true;
                break;

            case 'R':
                server_root = optarg;
                break;

            case 'h':
            default:    /* '?' */
                usage(av[0]);
        }
    }

    if (port_string == NULL)
        usage(av[0]);
    
    http_init_auth_config();

    /* We ignore SIGPIPE to prevent the process from terminating when it tries
     * to send data to a connection that the client already closed.
     * This may happen, in particular, in bufio_sendfile.
     */ 
    signal(SIGPIPE, SIG_IGN);

    fprintf(stderr, "Using port %s\n", port_string);
    server_loop(port_string);
    exit(EXIT_SUCCESS);
}

