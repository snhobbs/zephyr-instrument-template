/*
 * TCP logging backend.
 *
 * Listens for one client at a time on CONFIG_APP_LOG_NET_PORT.
 * Logs are forwarded only while a client is connected; when no
 * client is connected incoming log messages are silently dropped.
 */

#include "log_net.h"

#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log_backend.h>
#include <zephyr/logging/log_output.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/ring_buffer.h>

#define LOG_RING_SIZE    2048
#define LOG_FMT_BUF_SIZE 256
#define LOG_SEND_BUF_SIZE 256

RING_BUF_DECLARE(log_ring, LOG_RING_SIZE);
static K_MUTEX_DEFINE(log_ring_mtx);
static K_SEM_DEFINE(log_data_sem, 0, 1);
static atomic_t log_client_fd = ATOMIC_INIT(-1);

static int log_out_func(uint8_t *buf, size_t len, void *ctx)
{
	ARG_UNUSED(ctx);
	if (atomic_get(&log_client_fd) < 0) {
		return (int)len; /* drop when no client */
	}
	k_mutex_lock(&log_ring_mtx, K_FOREVER);
	ring_buf_put(&log_ring, buf, (uint32_t)len);
	k_mutex_unlock(&log_ring_mtx);
	k_sem_give(&log_data_sem);
	return (int)len;
}

static uint8_t log_fmt_buf[LOG_FMT_BUF_SIZE];
LOG_OUTPUT_DEFINE(log_net_output, log_out_func, log_fmt_buf, sizeof(log_fmt_buf));

static void backend_process(const struct log_backend *const backend,
			    union log_msg_generic *msg)
{
	ARG_UNUSED(backend);
	uint32_t flags = LOG_OUTPUT_FLAG_TIMESTAMP |
			 LOG_OUTPUT_FLAG_FORMAT_TIMESTAMP |
			 LOG_OUTPUT_FLAG_LEVEL |
			 LOG_OUTPUT_FLAG_COLORS;
	log_output_msg_process(&log_net_output, &msg->log, flags);
}

static void backend_panic(const struct log_backend *const backend)
{
	log_backend_deactivate(backend);
}

static const struct log_backend_api log_net_api = {
	.process = backend_process,
	.panic   = backend_panic,
};

LOG_BACKEND_DEFINE(log_net_backend, log_net_api, true);

/* Sender thread: drains ring buffer → open TCP socket */
#define LOG_SENDER_STACK_SIZE 2048
K_THREAD_STACK_DEFINE(log_sender_stack, LOG_SENDER_STACK_SIZE);
static struct k_thread log_sender_tid;

static void log_sender(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	uint8_t buf[LOG_SEND_BUF_SIZE];

	for (;;) {
		k_sem_take(&log_data_sem, K_FOREVER);

		int fd = (int)atomic_get(&log_client_fd);
		if (fd < 0) {
			k_mutex_lock(&log_ring_mtx, K_FOREVER);
			ring_buf_reset(&log_ring);
			k_mutex_unlock(&log_ring_mtx);
			continue;
		}

		uint32_t n;
		do {
			k_mutex_lock(&log_ring_mtx, K_FOREVER);
			n = ring_buf_get(&log_ring, buf, sizeof(buf));
			k_mutex_unlock(&log_ring_mtx);
			if (n > 0) {
				zsock_send(fd, buf, n, 0);
			}
		} while (n > 0);
	}
}

/* Server thread: accepts one log client at a time */
#define LOG_SERVER_STACK_SIZE 2048
K_THREAD_STACK_DEFINE(log_server_stack, LOG_SERVER_STACK_SIZE);
static struct k_thread log_server_tid;

static void log_server(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);

	int server = zsock_socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (server < 0) {
		printk("log_net: socket failed: %d\n", errno);
		return;
	}

	int opt = 1;
	zsock_setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

	struct sockaddr_in addr = {
		.sin_family = AF_INET,
		.sin_port   = htons(CONFIG_APP_LOG_NET_PORT),
		.sin_addr   = {.s_addr = INADDR_ANY},
	};

	if (zsock_bind(server, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		printk("log_net: bind failed: %d\n", errno);
		zsock_close(server);
		return;
	}

	zsock_listen(server, 1);

	for (;;) {
		int client = zsock_accept(server, NULL, NULL);
		if (client < 0) {
			continue;
		}

		/* Clear any backlog before client starts receiving */
		k_mutex_lock(&log_ring_mtx, K_FOREVER);
		ring_buf_reset(&log_ring);
		k_mutex_unlock(&log_ring_mtx);

		atomic_set(&log_client_fd, client);

		/* Block until client disconnects; inbound data is ignored */
		char dummy[1];
		while (zsock_recv(client, dummy, sizeof(dummy), 0) > 0) {
		}

		atomic_set(&log_client_fd, -1);
		zsock_close(client);
	}
}

void log_net_start(void)
{
	k_thread_create(&log_sender_tid, log_sender_stack,
			K_THREAD_STACK_SIZEOF(log_sender_stack), log_sender,
			NULL, NULL, NULL, K_PRIO_PREEMPT(10), 0, K_NO_WAIT);
	k_thread_name_set(&log_sender_tid, "log_net_send");

	k_thread_create(&log_server_tid, log_server_stack,
			K_THREAD_STACK_SIZEOF(log_server_stack), log_server,
			NULL, NULL, NULL, K_PRIO_COOP(7), 0, K_NO_WAIT);
	k_thread_name_set(&log_server_tid, "log_net_srv");
}
