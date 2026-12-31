/*
 * hero-logd: the kernel log and iOS's crash reports over Wi-Fi, read only, from a browser:
 *   http://PHONE:8080/KEY            the kernel log (dmesg)
 *   http://PHONE:8080/KEY/crashes    crash reports by name
 *   http://PHONE:8080/KEY/crash/NAME one of them
 * KEY is the first line of /private/var/herolte/logd.key (8 characters or more); without it this exits.
 * Plain HTTP: the key and the logs cross the network unencrypted, so a trusted Wi-Fi only. Never run on a phone.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

extern int proc_kmsgbuf(void *buffer, uint32_t buffersize);   /* libproc; root only */

#define KEY_FILE "/private/var/herolte/logd.key"
#define PORT 8080

static const char *const crash_dirs[] = {
   "/private/var/mobile/Library/Logs/CrashReporter",
   "/private/var/logs/CrashReporter",
};

static char key[128];

static void
send_all(int fd, const char *p, size_t n)
{
   while (n > 0) {
      ssize_t w = write(fd, p, n);
      if (w <= 0)
         return;
      p += w;
      n -= (size_t)w;
   }
}

static void
header(int fd, const char *status)
{
   char h[160];
   int n = snprintf(h, sizeof(h), "HTTP/1.0 %s\r\nContent-Type: text/plain; charset=utf-8\r\n"
                    "Cache-Control: no-store\r\nConnection: close\r\n\r\n", status);
   send_all(fd, h, (size_t)n);
}

static void
send_log(int fd)
{
   static char buf[1 << 20];
   int n = proc_kmsgbuf(buf, sizeof(buf));
   header(fd, "200 OK");
   if (n <= 0) {
      send_all(fd, "no kernel log (not root?)\n", 26);
      return;
   }
   for (int i = 0; i < n; i++)
      if (buf[i] == 0)
         buf[i] = ' ';
   send_all(fd, buf, (size_t)n);
}

static void
send_crash_list(int fd)
{
   header(fd, "200 OK");
   for (unsigned d = 0; d < sizeof(crash_dirs) / sizeof(crash_dirs[0]); d++) {
      DIR *dir = opendir(crash_dirs[d]);
      struct dirent *e;
      while (dir && (e = readdir(dir))) {
         if (e->d_name[0] == '.' || e->d_type != DT_REG)
            continue;
         send_all(fd, e->d_name, strlen(e->d_name));
         send_all(fd, "\n", 1);
      }
      if (dir)
         closedir(dir);
   }
}

/* A name from the list: one path component, and a regular file (no link out of the folder). */
static void
send_crash(int fd, const char *name)
{
   if (name[0] != 0 && name[0] != '.' && !strchr(name, '/')) {
      for (unsigned d = 0; d < sizeof(crash_dirs) / sizeof(crash_dirs[0]); d++) {
         char path[1024], buf[4096];
         struct stat st;
         snprintf(path, sizeof(path), "%s/%s", crash_dirs[d], name);
         int in = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
         if (in < 0)
            continue;
         if (fstat(in, &st) == 0 && S_ISREG(st.st_mode)) {
            ssize_t n;
            header(fd, "200 OK");
            while ((n = read(in, buf, sizeof(buf))) > 0)
               send_all(fd, buf, (size_t)n);
            close(in);
            return;
         }
         close(in);
      }
   }
   header(fd, "404 Not Found");
}

static void
serve(int fd)
{
   char req[1024];
   size_t got = 0;
   while (got < sizeof(req) - 1) {
      ssize_t n = read(fd, req + got, sizeof(req) - 1 - got);
      if (n <= 0)
         break;
      got += (size_t)n;
      req[got] = 0;
      if (strchr(req, '\n'))
         break;
   }
   req[got] = 0;
   char path[768];
   if (sscanf(req, "GET %767s", path) != 1)
      return;
   size_t k = strlen(key);
   if (path[0] != '/' || strncmp(path + 1, key, k) != 0 || (path[1 + k] != 0 && path[1 + k] != '/')) {
      sleep(2);                                   /* slows guessing: one client at a time */
      header(fd, "404 Not Found");
      return;
   }
   const char *rest = path + 1 + k;
   if (rest[0] == 0 || strcmp(rest, "/") == 0)
      send_log(fd);
   else if (strcmp(rest, "/crashes") == 0)
      send_crash_list(fd);
   else if (strncmp(rest, "/crash/", 7) == 0)
      send_crash(fd, rest + 7);                   /* names with spaces or %XX are not decoded */
   else
      header(fd, "404 Not Found");
}

int
main(void)
{
   FILE *f = fopen(KEY_FILE, "r");
   if (!f || !fgets(key, sizeof(key), f))
      return 1;
   fclose(f);
   key[strcspn(key, "\r\n \t")] = 0;
   if (strlen(key) < 8) {
      fprintf(stderr, "hero-logd: the key needs 8 characters or more\n");
      return 1;
   }
   signal(SIGPIPE, SIG_IGN);
   int s = socket(AF_INET, SOCK_STREAM, 0), one = 1;
   struct sockaddr_in a = { .sin_len = sizeof(a), .sin_family = AF_INET, .sin_port = htons(PORT) };
   setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
   if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(s, 4) != 0) {
      perror("hero-logd: listen");
      return 1;
   }
   for (;;) {
      int c = accept(s, NULL, NULL);
      if (c < 0) {
         sleep(1);
         continue;
      }
      struct timeval tv = { .tv_sec = 5 };
      setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
      setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
      serve(c);
      close(c);
   }
}
