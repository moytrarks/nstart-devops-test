#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>

namespace {

struct HttpResponse {
  int status = 500;
  std::string content_type = "text/plain";
  std::string body;
  unsigned long long request_count = 0;
};

std::string reason_phrase(int status) {
  switch (status) {
    case 200:
      return "OK";
    case 400:
      return "Bad Request";
    case 404:
      return "Not Found";
    case 405:
      return "Method Not Allowed";
    default:
      return "Internal Server Error";
  }
}

std::string build_response(const HttpResponse &resp) {
  std::ostringstream out;
  out << "HTTP/1.1 " << resp.status << " " << reason_phrase(resp.status) << "\r\n";
  out << "Content-Type: " << resp.content_type << "\r\n";
  out << "Content-Length: " << resp.body.size() << "\r\n";
  out << "Connection: close\r\n";
  out << "X-Request-Count: " << resp.request_count << "\r\n";
  out << "\r\n";
  out << resp.body;
  return out.str();
}

bool send_all(int fd, const std::string &data) {
  size_t total = 0;
  while (total < data.size()) {
    ssize_t sent = send(fd, data.data() + total, data.size() - total, 0);
    if (sent <= 0) {
      return false;
    }
    total += static_cast<size_t>(sent);
  }
  return true;
}

std::string get_query_value(const std::string &query, const std::string &key) {
  size_t pos = 0;
  while (pos < query.size()) {
    size_t amp = query.find('&', pos);
    if (amp == std::string::npos) {
      amp = query.size();
    }
    size_t eq = query.find('=', pos);
    if (eq != std::string::npos && eq < amp) {
      std::string k = query.substr(pos, eq - pos);
      if (k == key) {
        return query.substr(eq + 1, amp - eq - 1);
      }
    }
    pos = amp + 1;
  }
  return "";
}

HttpResponse handle_request(const std::string &method, const std::string &target,
                            unsigned long long request_count) {
  HttpResponse resp;
  resp.request_count = request_count;

  if (method != "GET") {
    resp.status = 405;
    resp.body = "Only GET is supported.\n";
    return resp;
  }

  std::string path = target;
  std::string query;
  size_t qpos = target.find('?');
  if (qpos != std::string::npos) {
    path = target.substr(0, qpos);
    query = target.substr(qpos + 1);
  }

  if (path == "/") {
    resp.status = 200;
    resp.content_type = "text/plain; charset=utf-8";
    resp.body = "test service: try /compute?value=7\n";
    return resp;
  }

  if (path == "/compute") {
    std::string value_str = get_query_value(query, "value");
    if (value_str.empty()) {
      resp.status = 400;
      resp.body = "Missing query parameter: value\n";
      return resp;
    }
    char *end = nullptr;
    long long value = std::strtoll(value_str.c_str(), &end, 10);
    if (end == value_str.c_str() || *end != '\0') {
      resp.status = 400;
      resp.body = "Invalid value; expected integer.\n";
      return resp;
    }
    long long result = value * value;
    std::ostringstream body;
    body << "{\"value\":" << value << ",\"square\":" << result << "}\n";
    resp.status = 200;
    resp.content_type = "application/json";
    resp.body = body.str();
    return resp;
  }

  resp.status = 404;
  resp.body = "Not found.\n";
  return resp;
}

}  // namespace

int main(int argc, char **argv) {
  int port = 8080;
  if (argc > 1) {
    int parsed = std::atoi(argv[1]);
    if (parsed <= 0 || parsed > 65535) {
      std::cerr << "Invalid port: " << argv[1] << "\n";
      return 1;
    }
    port = parsed;
  }

  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
    std::cerr << "socket failed: " << std::strerror(errno) << "\n";
    return 1;
  }

  int opt = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
    std::cerr << "setsockopt failed: " << std::strerror(errno) << "\n";
    close(server_fd);
    return 1;
  }

  sockaddr_in addr {};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = INADDR_ANY;
  addr.sin_port = htons(static_cast<uint16_t>(port));

  if (bind(server_fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) < 0) {
    std::cerr << "bind failed: " << std::strerror(errno) << "\n";
    close(server_fd);
    return 1;
  }

  if (listen(server_fd, 16) < 0) {
    std::cerr << "listen failed: " << std::strerror(errno) << "\n";
    close(server_fd);
    return 1;
  }

  std::cout << "listening on port " << port << "\n";

  unsigned long long request_count = 0;
  while (true) {
    sockaddr_in client_addr {};
    socklen_t client_len = sizeof(client_addr);
    int client_fd = accept(server_fd, reinterpret_cast<sockaddr *>(&client_addr), &client_len);
    if (client_fd < 0) {
      if (errno == EINTR) {
        continue;
      }
      std::cerr << "accept failed: " << std::strerror(errno) << "\n";
      continue;
    }

    ++request_count;

    char buffer[4096];
    ssize_t received = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
    if (received <= 0) {
      close(client_fd);
      continue;
    }
    buffer[received] = '\0';

    std::string request(buffer);
    size_t line_end = request.find("\r\n");
    std::string request_line = (line_end == std::string::npos)
                                   ? request
                                   : request.substr(0, line_end);

    std::istringstream line_stream(request_line);
    std::string method;
    std::string target;
    std::string version;
    line_stream >> method >> target >> version;

    HttpResponse resp = handle_request(method, target, request_count);
    std::string response_text = build_response(resp);
    send_all(client_fd, response_text);

    shutdown(client_fd, SHUT_RDWR);
    close(client_fd);
  }

  close(server_fd);
  return 0;
}
