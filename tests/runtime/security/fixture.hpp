#pragma once
#include <sys/wait.h>
#include <sys/socket.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <poll.h>
#include <fcntl.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
#include <cstdio>
#include <cstring>
#include <string>
#include <filesystem>
struct Fixture {
  pid_t pid = -1;
  int http_port = 0, https_port = 0, ws_port = 0, wss_port = 0, https_wrong_port = 0;
  std::string ca_pem, wrong_pem, dir;
  ~Fixture() {
    if (pid > 0) {
      ::kill(pid, SIGKILL);
      ::waitpid(pid, nullptr, 0);
    }
    if (!dir.empty()) std::filesystem::remove_all(dir);
  }
};

static bool FileExists(const std::string& p) {
  struct stat st{};
  return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

static std::string FindFixtureScript() {
  const char* env = std::getenv("ULTRA_NET_FIXTURE");
  if (env && FileExists(env)) return env;
  const char* candidates[] = {
      "net/tests/fixtures/local_servers.py", "fixtures/local_servers.py",
      __FILE__,  // يُحوَّل أدناه إلى المسار النسبي للسكربت
  };
  for (const char* c : candidates) {
    std::string p = c;
    if (p == __FILE__) {
      const size_t slash = p.find_last_of('/');
      p = (slash == std::string::npos ? p : p.substr(0, slash)) +
          "/../../../net/tests/fixtures/local_servers.py";
    }
    if (FileExists(p)) return p;
  }
  return {};
}

static bool StartFixture(Fixture* fx) {
  const std::string script = FindFixtureScript();
  if (script.empty()) {
    std::fprintf(stderr, "SKIP: fixture script not found\n");
    return false;
  }
  char tmpl[] = "/tmp/ultra-net-test-XXXXXX";
  const char* d = ::mkdtemp(tmpl);
  if (!d) return false;
  fx->dir = d;

  int pipefd[2] = {-1, -1};
  if (::pipe(pipefd) != 0) return false;
  const pid_t pid = ::fork();
  if (pid == 0) {
#if defined(__linux__)
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (::getppid() == 1) _exit(127);
#endif
    ::close(pipefd[0]);
    ::dup2(pipefd[1], STDOUT_FILENO);
    ::close(pipefd[1]);
    int logfd =
        ::open((std::string(d) + "/server.log").c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (logfd >= 0) {
      ::dup2(logfd, STDERR_FILENO);
      ::close(logfd);
    }
    ::execlp("python3", "python3", script.c_str(), d, static_cast<char*>(nullptr));
    _exit(127);
  }
  ::close(pipefd[1]);
  fx->pid = pid;
  // اقرأ PORTS من stdout (مهلة 15 ثانية)
  std::string line;
  char ch = 0;
  for (int i = 0; i < 15 * 100 && line.find('\n') == std::string::npos; ++i) {
    pollfd pfd{pipefd[0], POLLIN, 0};
    const int rc = ::poll(&pfd, 1, 100);
    if (rc > 0) {
      const ssize_t n = ::read(pipefd[0], &ch, 1);
      if (n <= 0) break;
      line += ch;
    }
  }
  ::close(pipefd[0]);
  if (line.find("PORTS ") != 0) {
    std::fprintf(stderr, "SKIP: fixture did not report PORTS (got: %.200s)\n", line.c_str());
    return false;
  }
  // PORTS http=N https=N ws=N wss=N ca=PATH wrong=PATH
  const char* p = line.c_str() + 6;
  int http = 0, https = 0, ws = 0, wss = 0;
  char ca[1024] = {}, wrong[1024] = {};
  int httpsw = 0;
  if (std::sscanf(p, "http=%d https=%d ws=%d wss=%d httpsw=%d ca=%1023s wrong=%1023s", &http,
                  &https, &ws, &wss, &httpsw, ca, wrong) != 7) {
    std::fprintf(stderr, "SKIP: fixture PORTS parse failed: %.200s\n", line.c_str());
    return false;
  }
  fx->http_port = http;
  fx->https_port = https;
  fx->ws_port = ws;
  fx->wss_port = wss;
  fx->https_wrong_port = httpsw;
  fx->ca_pem = ca;
  fx->wrong_pem = wrong;
  return true;
}

static std::string UrlOf(const Fixture& fx, const char* scheme) {
  if (std::strcmp(scheme, "http") == 0) return "http://127.0.0.1:" + std::to_string(fx.http_port);
  if (std::strcmp(scheme, "https") == 0)
    return "https://localhost:" + std::to_string(fx.https_port);
  if (std::strcmp(scheme, "ws") == 0) return "ws://127.0.0.1:" + std::to_string(fx.ws_port);
  return "wss://localhost:" + std::to_string(fx.wss_port);
}
