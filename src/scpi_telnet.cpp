#include "scpi_telnet.hpp"
#include "scpi.hpp"
#include "scpi/scpi.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <zephyr/app_version.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/sys/ring_buffer.h>

LOG_MODULE_REGISTER(scpi_server, LOG_LEVEL_DBG);

/* Configuration */
#ifdef CONFIG_ZVFS_POLL_MAX
#define NUM_FDS CONFIG_ZVFS_POLL_MAX
#else
#define NUM_FDS 5
#endif

#define BIND_PORT 5025
#define BUFFER_SIZE 1024
#define MAX_CLIENTS (NUM_FDS - 1)

/* Client connection structure */
struct client_conn {
  int fd;
  struct ring_buf rx_buf;
  struct ring_buf tx_buf;
  uint8_t rx_data[BUFFER_SIZE];
  uint8_t tx_data[BUFFER_SIZE];
  bool active;
};

struct ServerState {
  struct pollfd pollfds[NUM_FDS];
  struct client_conn clients[MAX_CLIENTS];
  int pollnum;
  int num_clients;
};

// Forward declarations
static void process_scpi_command(ServerState *p_server_state,
                                 struct client_conn *client);
static void pollfds_update_events(ServerState *p_server_state, int fd,
                                  short events);

void init_server_state(ServerState *p_server_state) {
  /* Initialize client array */
  memset(p_server_state->clients, 0, sizeof(p_server_state->clients));
  for (int i = 0; i < MAX_CLIENTS; i++) {
    p_server_state->clients[i].fd = -1;
    p_server_state->clients[i].active = false;
  }
  p_server_state->pollnum = 0;
  p_server_state->num_clients = 0;
}

#define fatal(msg, ...)                                                        \
  {                                                                            \
    printf("Error: " msg "\n", ##__VA_ARGS__);                                 \
    return -1;                                                                 \
  }

// Global SCPI context (declare at file scope)
static scpi_t *g_scpi_context = NULL;
static struct client_conn *g_current_client = NULL;

// Modified SCPI_Write to write to the current client's TX buffer
static size_t SCPI_Write(scpi_t *context, const char *data, size_t len) {
  if (g_current_client && g_current_client->active) {
    uint32_t written =
        ring_buf_put(&g_current_client->tx_buf, (const uint8_t *)data, len);
    if (written < len) {
      printf("Warning: TX buffer overflow, dropped %zu bytes\n", len - written);
    }
    return written;
  }
  return len;
}

static int SCPI_Error(scpi_t *context, int_fast16_t err) {
  char buff[32];
  int len = snprintf(buff, sizeof(buff), "SCPI Error: %d\r\n", (int)err);
  if (len > 0) {
    SCPI_Write(context, buff, len);
  }
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Control(scpi_t *context, scpi_ctrl_name_t ctrl,
                                  scpi_reg_val_t val) {
  // Handle control events if needed
  return SCPI_RES_OK;
}

static scpi_result_t SCPI_Reset(scpi_t *context) { return SCPI_RES_OK; }

static scpi_result_t SCPI_Flush(scpi_t *context) { return SCPI_RES_OK; }

// SCPI buffers and interface
static std::array<uint8_t, 256> scpi_input_buffer{};
static std::array<scpi_error_t, 8> scpi_error_buffer{};
static ScpiInterfaceContainer scpi_interface(
    {COMPANY, BOARD_IDENTITY, APP_VERSION_EXTENDED_STRING, ""},
    {scpi_commands_table.data(), scpi_commands_table.size()},
    {scpi_input_buffer.data(), scpi_input_buffer.size()},
    {scpi_error_buffer.data(), scpi_error_buffer.size()},
    {SCPI_Error, SCPI_Write, SCPI_Control, SCPI_Flush, SCPI_Reset});

static void setblocking(int fd, bool val) {
  int fl, res;

  fl = fcntl(fd, F_GETFL, 0);
  if (fl == -1) {
    printf("fcntl(F_GETFL) failed: %d\n", errno);
    return;
  }

  if (val) {
    fl &= ~O_NONBLOCK;
  } else {
    fl |= O_NONBLOCK;
  }

  res = fcntl(fd, F_SETFL, fl);
  if (res == -1) {
    printf("fcntl(F_SETFL) failed: %d\n", errno);
  }
}

static int pollfds_add(ServerState *p_server_state, int fd, short events) {
  if (p_server_state->pollnum >= NUM_FDS) {
    return -1;
  }

  p_server_state->pollfds[p_server_state->pollnum].fd = fd;
  p_server_state->pollfds[p_server_state->pollnum].events = events;
  p_server_state->pollfds[p_server_state->pollnum].revents = 0;
  p_server_state->pollnum++;

  return 0;
}

static void pollfds_del(ServerState *p_server_state, int fd) {
  for (int i = 0; i < p_server_state->pollnum; i++) {
    if (p_server_state->pollfds[i].fd == fd) {
      /* Move last element to this position */
      if (i < p_server_state->pollnum - 1) {
        p_server_state->pollfds[i] =
            p_server_state->pollfds[p_server_state->pollnum - 1];
      }
      p_server_state->pollnum--;
      break;
    }
  }
}

static void pollfds_update_events(ServerState *p_server_state, int fd,
                                  short events) {
  for (int i = 0; i < p_server_state->pollnum; i++) {
    if (p_server_state->pollfds[i].fd == fd) {
      p_server_state->pollfds[i].events = events;
      break;
    }
  }
}

static struct client_conn *client_alloc(ServerState *p_server_state, int fd) {
  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (!p_server_state->clients[i].active) {
      p_server_state->clients[i].fd = fd;
      p_server_state->clients[i].active = true;
      ring_buf_init(&p_server_state->clients[i].rx_buf,
                    sizeof(p_server_state->clients[i].rx_data),
                    p_server_state->clients[i].rx_data);
      ring_buf_init(&p_server_state->clients[i].tx_buf,
                    sizeof(p_server_state->clients[i].tx_data),
                    p_server_state->clients[i].tx_data);
      p_server_state->num_clients++;
      return &p_server_state->clients[i];
    }
  }
  return NULL;
}

static struct client_conn *client_find(ServerState *p_server_state, int fd) {
  for (int i = 0; i < MAX_CLIENTS; i++) {
    if (p_server_state->clients[i].active &&
        p_server_state->clients[i].fd == fd) {
      return &p_server_state->clients[i];
    }
  }
  return NULL;
}

static void client_free(ServerState *p_server_state,
                        struct client_conn *client) {
  if (client && client->active) {
    pollfds_del(p_server_state, client->fd);
    close(client->fd);
    client->active = false;
    client->fd = -1;
    p_server_state->num_clients--;
    printf("Connection fd=%d closed\n", client->fd);
  }
}

// Single unified process_scpi_command implementation
static void process_scpi_command(ServerState *p_server_state,
                                 struct client_conn *client) {
  uint8_t cmd_buf[256];
  uint32_t available;
  uint32_t i;
  bool found_terminator = false;

  /* Look for command terminator (\n or \r\n) */
  available = ring_buf_size_get(&client->rx_buf);
  if (available == 0) {
    return;
  }

  /* Peek at the buffer to find terminator */
  uint32_t peeked =
      ring_buf_peek(&client->rx_buf, cmd_buf, MIN(available, sizeof(cmd_buf)));

  for (i = 0; i < peeked; i++) {
    if (cmd_buf[i] == '\n') {
      found_terminator = true;
      i++; /* Include the newline */
      break;
    }
  }

  if (!found_terminator) {
    /* No complete command yet */
    if (available >= sizeof(cmd_buf)) {
      /* Buffer full without terminator - error */
      printf("Command too long, flushing buffer\n");
      ring_buf_reset(&client->rx_buf);
    }
    return;
  }

  /* Extract the command */
  ring_buf_get(&client->rx_buf, cmd_buf, i);

  /* Process the full line with SCPI parser */
  if (i > 0 && g_scpi_context) {
    /* Set the current client context for SCPI_Write */
    g_current_client = client;

    /* Feed the complete line (including \n) to SCPI_Input */
    SCPI_Input(g_scpi_context, (const char *)cmd_buf, i);

    /* Clear the current client context */
    g_current_client = NULL;

    /* Enable TX if we have data to send */
    if (!ring_buf_is_empty(&client->tx_buf)) {
      pollfds_update_events(p_server_state, client->fd, POLLIN | POLLOUT);
    }
  }

  /* Check for more commands */
  if (ring_buf_size_get(&client->rx_buf) > 0) {
    process_scpi_command(p_server_state, client);
  }
}

static void handle_client_rx(ServerState *p_server_state,
                             struct client_conn *client) {
  uint8_t temp_buf[256];
  int len;

  /* Read data from socket */
  len = recv(client->fd, temp_buf, sizeof(temp_buf), 0);

  if (len < 0) {
    if (errno != EAGAIN && errno != EWOULDBLOCK) {
      printf("recv error: %d\n", errno);
      client_free(p_server_state, client);
    }
    return;
  }

  if (len == 0) {
    /* Connection closed */
    client_free(p_server_state, client);
    return;
  }

  /* Put data into RX ring buffer */
  uint32_t written = ring_buf_put(&client->rx_buf, temp_buf, len);
  if (written < (uint32_t)len) {
    LOG_WRN("RX buffer overflow, dropped %d bytes", len - written);
  }

  /* Process SCPI commands */
  process_scpi_command(p_server_state, client);
}

// Single unified handle_client_tx implementation
static void handle_client_tx(ServerState *p_server_state,
                             struct client_conn *client) {
  uint8_t temp_buf[256];
  uint32_t to_send;
  int sent;

  /* Poll: try to send data if available */
  while (!ring_buf_is_empty(&client->tx_buf)) {
    /* Get data from TX ring buffer */
    to_send = ring_buf_get(&client->tx_buf, temp_buf, sizeof(temp_buf));
    if (to_send == 0) {
      break;
    }

    /* Send data */
    sent = send(client->fd, temp_buf, to_send, 0);

    if (sent < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        /* Put data back and wait */
        ring_buf_put(&client->tx_buf, temp_buf, to_send);
        return;
      } else {
        printf("send error: %d\n", errno);
        client_free(p_server_state, client);
        return;
      }
    }

    /* Put back unsent data */
    if (sent < (int)to_send) {
      ring_buf_put(&client->tx_buf, temp_buf + sent, to_send - sent);
      /* Can't send more now, wait for next poll */
      return;
    }
  }

  /* Update poll events - disable POLLOUT if TX buffer is empty */
  if (ring_buf_is_empty(&client->tx_buf)) {
    pollfds_update_events(p_server_state, client->fd, POLLIN);
  }
}

static void handle_new_connection(ServerState *p_server_state, int server_fd) {
  struct sockaddr_storage client_addr;
  socklen_t client_addr_len = sizeof(client_addr);
  char addr_str[INET_ADDRSTRLEN];
  int client_fd;
  struct client_conn *client;

  client_fd =
      accept(server_fd, (struct sockaddr *)&client_addr, &client_addr_len);

  if (client_fd < 0) {
    printf("accept error: %d\n", errno);
    return;
  }

  void *addr = &((struct sockaddr_in *)&client_addr)->sin_addr;
  inet_ntop(client_addr.ss_family, addr, addr_str, sizeof(addr_str));

  /* Allocate client structure */
  client = client_alloc(p_server_state, client_fd);
  if (!client) {
    const char msg[] = "Too many connections\r\n";
    send(client_fd, msg, sizeof(msg) - 1, 0);
    close(client_fd);
    printf("Rejected connection from %s (too many clients)\n", addr_str);
    return;
  }

  /* Configure socket */
  setblocking(client_fd, false);

  /* Add to poll */
  if (pollfds_add(p_server_state, client_fd, POLLIN) < 0) {
    client_free(p_server_state, client);
    printf("Failed to add client to poll\n");
    return;
  }

  printf("Connection from %s fd=%d (total clients: %d)\n", addr_str, client_fd,
         p_server_state->num_clients);
}

int run_scpi_server(void) {
  int server_fd;
  int res;
  struct sockaddr_in bind_addr = {
      .sin_family = AF_INET,
      .sin_port = htons(BIND_PORT),
      .sin_addr =
          {
              .s_addr = htonl(INADDR_ANY),
          },
  };

  ServerState server_state;
  init_server_state(&server_state);

  /* Initialize SCPI context */
  g_scpi_context = &scpi_interface.scpi_context_;
  if (!g_scpi_context) {
    fatal("Failed to get SCPI context");
  }

  /* Create server socket */
  server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (server_fd < 0) {
    fatal("socket: %d", errno);
  }

  /* Enable address reuse */
  int opt = 1;
  setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

  /* Bind */
  res = bind(server_fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr));
  if (res < 0) {
    close(server_fd);
    fatal("bind: %d", errno);
  }

  /* Listen */
  res = listen(server_fd, 5);
  if (res < 0) {
    close(server_fd);
    fatal("listen: %d", errno);
  }

  /* Set non-blocking */
  setblocking(server_fd, false);

  /* Add server socket to poll */
  pollfds_add(&server_state, server_fd, POLLIN);

  printf("SCPI TCP server listening on port %d\n", BIND_PORT);

  /* Main loop */
  while (1) {
    res = poll(server_state.pollfds, server_state.pollnum, -1);

    if (res < 0) {
      printf("poll error: %d\n", errno);
      k_sleep(K_MSEC(100));
      continue;
    }

    /* Process poll events */
    for (int i = 0; i < server_state.pollnum; i++) {
      if (server_state.pollfds[i].revents == 0) {
        continue;
      }

      int fd = server_state.pollfds[i].fd;

      /* Server socket - new connection */
      if (fd == server_fd) {
        if (server_state.pollfds[i].revents & POLLIN) {
          handle_new_connection(&server_state, server_fd);
        }
        continue;
      }

      /* Client socket */
      struct client_conn *client = client_find(&server_state, fd);
      if (!client) {
        continue;
      }

      /* Handle errors */
      if (server_state.pollfds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
        client_free(&server_state, client);
        continue;
      }

      /* Handle RX */
      if (server_state.pollfds[i].revents & POLLIN) {
        handle_client_rx(&server_state, client);
      }

      /* Handle TX */
      if (server_state.pollfds[i].revents & POLLOUT) {
        handle_client_tx(&server_state, client);
      }
    }
  }

  close(server_fd);
  return 0;
}
