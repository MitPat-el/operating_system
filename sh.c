// Shell.

#include "types.h"
#include "user.h"
#include "fcntl.h"
#include "stat.h"
#include "fs.h"


#define MAXHIST 100
#define MAXCMD 512

struct {
  char cmds[MAXHIST][MAXCMD];
  int count;
  int current;
} history;

// Parsed command representation
#define EXEC  1
#define REDIR 2
#define PIPE  3
#define LIST  4
#define BACK  5

#define MAXARGS 10

struct cmd {
  int type;
};

struct execcmd {
  int type;
  char *argv[MAXARGS];
  char *eargv[MAXARGS];
};

struct redircmd {
  int type;
  struct cmd *cmd;
  char *file;
  char *efile;
  int mode;
  int fd;
};

struct pipecmd {
  int type;
  struct cmd *left;
  struct cmd *right;
};

struct listcmd {
  int type;
  struct cmd *left;
  struct cmd *right;
};

struct backcmd {
  int type;
  struct cmd *cmd;
};

int fork1(void);  // Fork but panics on failure.
void panic(char*);
struct cmd *parsecmd(char*);

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winfinite-recursion"
// Execute cmd.  Never returns.
void
runcmd(struct cmd *cmd)
{
  int p[2];
  struct backcmd *bcmd;
  struct execcmd *ecmd;
  struct listcmd *lcmd;
  struct pipecmd *pcmd;
  struct redircmd *rcmd;

  if(cmd == 0)
    exit();

  switch(cmd->type){
  default:
    panic("runcmd");

  case EXEC:
    ecmd = (struct execcmd*)cmd;
    if(ecmd->argv[0] == 0)
      exit();
    exec(ecmd->argv[0], ecmd->argv);
    printf(2, "exec %s failed\n", ecmd->argv[0]);
    break;

  case REDIR:
    rcmd = (struct redircmd*)cmd;
    close(rcmd->fd);
    if(open(rcmd->file, rcmd->mode) < 0){
      printf(2, "open %s failed\n", rcmd->file);
      exit();
    }
    runcmd(rcmd->cmd);
    break;

  case LIST:
    lcmd = (struct listcmd*)cmd;
    if(fork1() == 0)
      runcmd(lcmd->left);
    wait();
    runcmd(lcmd->right);
    break;

  case PIPE:
    pcmd = (struct pipecmd*)cmd;
    if(pipe(p) < 0)
      panic("pipe");
    if(fork1() == 0){
      close(1);
      dup(p[1]);
      close(p[0]);
      close(p[1]);
      runcmd(pcmd->left);
    }
    if(fork1() == 0){
      close(0);
      dup(p[0]);
      close(p[0]);
      close(p[1]);
      runcmd(pcmd->right);
    }
    close(p[0]);
    close(p[1]);
    wait();
    wait();
    break;

  case BACK:
    bcmd = (struct backcmd*)cmd;
    if(fork1() == 0)
      runcmd(bcmd->cmd);
    break;
  }
  exit();
}
#pragma GCC diagnostic pop

int
getcmd(char *buf, int nbuf)
{
  printf(2, "$ ");
  memset(buf, 0, nbuf);
  gets(buf, nbuf);
  if(buf[0] == 0) // EOF
    return -1;
  return 0;
}

// String comparison up to n characters
int 
strncmp(const char *s1, const char *s2, uint n)
{
  while(n > 0 && *s1 && *s1 == *s2) {
    n--;
    s1++;
    s2++;
  }
  if(n == 0)
    return 0;
  return (uchar)*s1 - (uchar)*s2;
}

// String concatenation
char*
strcat(char *dest, const char *src)
{
  char *d = dest;
  while(*d) d++;
  while((*d++ = *src++));
  return dest;
}

void 
init_history(void) 
{
  history.count = 0;
  history.current = -1;
}

void 
add_history(char *cmd) 
{
  int len = strlen(cmd);
  
  if (len > 0 && cmd[len-1] == '\n')
    cmd[len-1] = 0;
  
  if (strlen(cmd) == 0) 
    return;
  
  int idx = history.count % MAXHIST;
  strcpy(history.cmds[idx], cmd);
  history.count++;
  history.current = history.count;
}

char* 
history_prev(void) 
{
  if (history.count == 0) 
    return 0;
  
  if (history.current > 0)
    history.current--;
  
  int idx = history.current % MAXHIST;
  return history.cmds[idx];
}

char* 
history_next(void) 
{
  if (history.count == 0) 
    return 0;
  
  if (history.current < history.count - 1) {
    history.current++;
    int idx = history.current % MAXHIST;
    return history.cmds[idx];
  } else {
    history.current = history.count;
    return "";
  }
}

void 
clear_line(int len)
{
  int i;
  for (i = 0; i < len; i++) {
    printf(2, "\b \b");
  }
}

char* 
tab_complete(char *partial) 
{
  static char completed[MAXCMD];
  struct stat st;
  struct dirent de;
  int fd;
  int partial_len = strlen(partial);
  
  if (partial_len == 0)
    return 0;
  
  char *token_start = partial + partial_len - 1;
  while (token_start > partial && *(token_start-1) != ' ' && *(token_start-1) != '/')
    token_start--;
  
  int token_len = strlen(token_start);
  
  if ((fd = open(".", 0)) < 0)
    return 0;
  
  int matches = 0;
  char first_match[DIRSIZ + 1];
  first_match[0] = 0;
  
  while (read(fd, &de, sizeof(de)) == sizeof(de)) {
    if (de.inum == 0)
      continue;
    
    if (de.name[0] == '.' && token_start[0] != '.')
      continue;
    
    if (strncmp(de.name, token_start, token_len) == 0) {
      if (matches == 0) {
        memmove(first_match, de.name, DIRSIZ);
        first_match[DIRSIZ] = 0;
      }
      matches++;
    }
  }
  close(fd);
  
  if (matches == 1) {
    int prefix_len = token_start - partial;
    memmove(completed, partial, prefix_len);
    completed[prefix_len] = 0;
    
    strcat(completed, first_match);
    
    char path[128];
    strcpy(path, first_match);
    if (stat(path, &st) >= 0 && st.type == T_DIR) {
      strcat(completed, "/");
    } else {
      strcat(completed, " ");
    }
    return completed;
  }
  
  if (matches > 1) {
    printf(2, "\n");
    fd = open(".", 0);
    while (read(fd, &de, sizeof(de)) == sizeof(de)) {
      if (de.inum == 0)
        continue;
      if (de.name[0] == '.' && token_start[0] != '.')
        continue;
      if (strncmp(de.name, token_start, token_len) == 0) {
        printf(2, "%s  ", de.name);
      }
    }
    close(fd);
    printf(2, "\n$ %s", partial);
  }
  
  return 0;
}

int
getcmd_enhanced(char *buf, int nbuf)
{
  int i = 0;
  char c;
  
  printf(2, "$ ");
  memset(buf, 0, nbuf);
  
  while (1) {
    if (read(0, &c, 1) != 1)
      return -1;
    
    if (c == 27) { // ESC
      char seq[2];
      if (read(0, &seq[0], 1) != 1) continue;
      if (read(0, &seq[1], 1) != 1) continue;
      
      if (seq[0] == '[') {
        if (seq[1] == 'A' || seq[1] == 65) { // Up arrow
          char *prev = history_prev();
          if (prev) {
            clear_line(i);
            strcpy(buf, prev);
            printf(2, "%s", buf);
            i = strlen(buf);
          }
          continue;
        }
        else if (seq[1] == 'B' || seq[1] == 66) { // Down arrow
          char *next = history_next();
          if (next) {
            clear_line(i);
            strcpy(buf, next);
            printf(2, "%s", buf);
            i = strlen(buf);
          }
          continue;
        }
        else if (seq[1] == 'C' || seq[1] == 67) { // Right arrow
          continue;
        }
        else if (seq[1] == 'D' || seq[1] == 68) { // Left arrow
          continue;
        }
      }
      // VT100 style: ESC O A/B/C/D
      else if (seq[0] == 'O') {
        if (seq[1] == 'A') { // Up arrow
          char *prev = history_prev();
          if (prev) {
            clear_line(i);
            strcpy(buf, prev);
            printf(2, "%s", buf);
            i = strlen(buf);
          }
          continue;
        }
        else if (seq[1] == 'B') { // Down arrow
          char *next = history_next();
          if (next) {
            clear_line(i);
            strcpy(buf, next);
            printf(2, "%s", buf);
            i = strlen(buf);
          }
          continue;
        }
      }
      continue;
    }
    
    if (c == '\t') {
      buf[i] = 0;
      char *completion = tab_complete(buf);
      if (completion) {
        clear_line(i);
        strcpy(buf, completion);
        printf(2, "%s", buf);
        i = strlen(buf);
      }
      continue;
    }
    
    if (c == '\b' || c == 127) {
      if (i > 0) {
        i--;
        printf(2, "\b \b");
      }
      continue;
    }
    
    if (c == '\n' || c == '\r') {
      printf(2, "\n");
      buf[i] = '\n';
      buf[i+1] = 0;
      if (i > 0)
        add_history(buf);
      return 0;
    }
    
    if (i < nbuf - 1) {
      buf[i++] = c;
      printf(2, "%c", c);
    }
  }
}

int
main(void)
{
  static char buf[100];
  int fd;

  // Ensure that three file descriptors are open.
  while((fd = open("console", O_RDWR)) >= 0){
    if(fd >= 3){
      close(fd);
      break;
    }
  }

  // Initialize command history
  init_history();

  // Read and run input commands.
  while(getcmd_enhanced(buf, sizeof(buf)) >= 0){
    if(buf[0] == 'c' && buf[1] == 'd' && buf[2] == ' '){
      // Chdir must be called by the parent, not the child.
      buf[strlen(buf)-1] = 0;  // chop \n
      if(chdir(buf+3) < 0)
        printf(2, "cannot cd %s\n", buf+3);
      continue;
    }
    if(fork1() == 0)
      runcmd(parsecmd(buf));
    wait();
  }
  exit();
}

void
panic(char *s)
{
  printf(2, "%s\n", s);
  exit();
}

int
fork1(void)
{
  int pid;

  pid = fork();
  if(pid == -1)
    panic("fork");
  return pid;
}

//PAGEBREAK!
// Constructors

struct cmd*
execcmd(void)
{
  struct execcmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = EXEC;
  return (struct cmd*)cmd;
}

struct cmd*
redircmd(struct cmd *subcmd, char *file, char *efile, int mode, int fd)
{
  struct redircmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = REDIR;
  cmd->cmd = subcmd;
  cmd->file = file;
  cmd->efile = efile;
  cmd->mode = mode;
  cmd->fd = fd;
  return (struct cmd*)cmd;
}

struct cmd*
pipecmd(struct cmd *left, struct cmd *right)
{
  struct pipecmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = PIPE;
  cmd->left = left;
  cmd->right = right;
  return (struct cmd*)cmd;
}

struct cmd*
listcmd(struct cmd *left, struct cmd *right)
{
  struct listcmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = LIST;
  cmd->left = left;
  cmd->right = right;
  return (struct cmd*)cmd;
}

struct cmd*
backcmd(struct cmd *subcmd)
{
  struct backcmd *cmd;

  cmd = malloc(sizeof(*cmd));
  memset(cmd, 0, sizeof(*cmd));
  cmd->type = BACK;
  cmd->cmd = subcmd;
  return (struct cmd*)cmd;
}
//PAGEBREAK!
// Parsing

char whitespace[] = " \t\r\n\v";
char symbols[] = "<|>&;()";

int
gettoken(char **ps, char *es, char **q, char **eq)
{
  char *s;
  int ret;

  s = *ps;
  while(s < es && strchr(whitespace, *s))
    s++;
  if(q)
    *q = s;
  ret = *s;
  switch(*s){
  case 0:
    break;
  case '|':
  case '(':
  case ')':
  case ';':
  case '&':
  case '<':
    s++;
    break;
  case '>':
    s++;
    if(*s == '>'){
      ret = '+';
      s++;
    }
    break;
  default:
    ret = 'a';
    while(s < es && !strchr(whitespace, *s) && !strchr(symbols, *s))
      s++;
    break;
  }
  if(eq)
    *eq = s;

  while(s < es && strchr(whitespace, *s))
    s++;
  *ps = s;
  return ret;
}

int
peek(char **ps, char *es, char *toks)
{
  char *s;

  s = *ps;
  while(s < es && strchr(whitespace, *s))
    s++;
  *ps = s;
  return *s && strchr(toks, *s);
}

struct cmd *parseline(char**, char*);
struct cmd *parsepipe(char**, char*);
struct cmd *parseexec(char**, char*);
struct cmd *nulterminate(struct cmd*);

struct cmd*
parsecmd(char *s)
{
  char *es;
  struct cmd *cmd;

  es = s + strlen(s);
  cmd = parseline(&s, es);
  peek(&s, es, "");
  if(s != es){
    printf(2, "leftovers: %s\n", s);
    panic("syntax");
  }
  nulterminate(cmd);
  return cmd;
}

struct cmd*
parseline(char **ps, char *es)
{
  struct cmd *cmd;

  cmd = parsepipe(ps, es);
  while(peek(ps, es, "&")){
    gettoken(ps, es, 0, 0);
    cmd = backcmd(cmd);
  }
  if(peek(ps, es, ";")){
    gettoken(ps, es, 0, 0);
    cmd = listcmd(cmd, parseline(ps, es));
  }
  return cmd;
}

struct cmd*
parsepipe(char **ps, char *es)
{
  struct cmd *cmd;

  cmd = parseexec(ps, es);
  if(peek(ps, es, "|")){
    gettoken(ps, es, 0, 0);
    cmd = pipecmd(cmd, parsepipe(ps, es));
  }
  return cmd;
}

struct cmd*
parseredirs(struct cmd *cmd, char **ps, char *es)
{
  int tok;
  char *q, *eq;

  while(peek(ps, es, "<>")){
    tok = gettoken(ps, es, 0, 0);
    if(gettoken(ps, es, &q, &eq) != 'a')
      panic("missing file for redirection");
    switch(tok){
    case '<':
      cmd = redircmd(cmd, q, eq, O_RDONLY, 0);
      break;
    case '>':
      cmd = redircmd(cmd, q, eq, O_WRONLY|O_CREATE, 1);
      break;
    case '+':  // >>
      cmd = redircmd(cmd, q, eq, O_WRONLY|O_CREATE, 1);
      break;
    }
  }
  return cmd;
}

struct cmd*
parseblock(char **ps, char *es)
{
  struct cmd *cmd;

  if(!peek(ps, es, "("))
    panic("parseblock");
  gettoken(ps, es, 0, 0);
  cmd = parseline(ps, es);
  if(!peek(ps, es, ")"))
    panic("syntax - missing )");
  gettoken(ps, es, 0, 0);
  cmd = parseredirs(cmd, ps, es);
  return cmd;
}

struct cmd*
parseexec(char **ps, char *es)
{
  char *q, *eq;
  int tok, argc;
  struct execcmd *cmd;
  struct cmd *ret;

  if(peek(ps, es, "("))
    return parseblock(ps, es);

  ret = execcmd();
  cmd = (struct execcmd*)ret;

  argc = 0;
  ret = parseredirs(ret, ps, es);
  while(!peek(ps, es, "|)&;")){
    if((tok=gettoken(ps, es, &q, &eq)) == 0)
      break;
    if(tok != 'a')
      panic("syntax");
    cmd->argv[argc] = q;
    cmd->eargv[argc] = eq;
    argc++;
    if(argc >= MAXARGS)
      panic("too many args");
    ret = parseredirs(ret, ps, es);
  }
  cmd->argv[argc] = 0;
  cmd->eargv[argc] = 0;
  return ret;
}

// NUL-terminate all the counted strings.
struct cmd*
nulterminate(struct cmd *cmd)
{
  int i;
  struct backcmd *bcmd;
  struct execcmd *ecmd;
  struct listcmd *lcmd;
  struct pipecmd *pcmd;
  struct redircmd *rcmd;

  if(cmd == 0)
    return 0;

  switch(cmd->type){
  case EXEC:
    ecmd = (struct execcmd*)cmd;
    for(i=0; ecmd->argv[i]; i++)
      *ecmd->eargv[i] = 0;
    break;

  case REDIR:
    rcmd = (struct redircmd*)cmd;
    nulterminate(rcmd->cmd);
    *rcmd->efile = 0;
    break;

  case PIPE:
    pcmd = (struct pipecmd*)cmd;
    nulterminate(pcmd->left);
    nulterminate(pcmd->right);
    break;

  case LIST:
    lcmd = (struct listcmd*)cmd;
    nulterminate(lcmd->left);
    nulterminate(lcmd->right);
    break;

  case BACK:
    bcmd = (struct backcmd*)cmd;
    nulterminate(bcmd->cmd);
    break;
  }
  return cmd;
}
