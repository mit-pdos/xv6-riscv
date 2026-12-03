//
// File-system system calls.
// Mostly argument checking, since we don't trust
// user code, and calls into file.c and fs.c.
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "stat.h"
#include "spinlock.h"
#include "proc.h"
#include "fs.h"
#include "sleeplock.h"
#include "file.h"
#include "fcntl.h"

static struct sleeplock namespace_lock;

void
namespaceinit(void)
{
  initsleeplock(&namespace_lock, "namespace");
}

// Fetch the nth word-sized system call argument as a file descriptor
// and return both the descriptor and the corresponding struct file.
static int
argfd(int n, int *pfd, struct file **pf)
{
  int fd;
  struct file *f;

  argint(n, &fd);
  if (fd < 0 || fd >= NOFILE || (f = myproc()->ofile[fd]) == 0)
    return -1;
  if (pfd)
    *pfd = fd;
  if (pf)
    *pf = f;
  return 0;
}

// Allocate a file descriptor for the given file.
// Takes over file reference from caller on success.
static int
fdalloc(struct file *f)
{
  int fd;
  struct proc *p = myproc();

  for (fd = 0; fd < NOFILE; fd++) {
    if (p->ofile[fd] == 0) {
      p->ofile[fd] = f;
      return fd;
    }
  }
  return -1;
}

uint64
sys_dup(void)
{
  struct file *f;
  int fd;

  if (argfd(0, 0, &f) < 0)
    return -1;
  if ((fd = fdalloc(f)) < 0)
    return -1;
  filedup(f);
  return fd;
}

uint64
sys_read(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if (argfd(0, 0, &f) < 0)
    return -1;
  return fileread(f, p, n);
}

uint64
sys_write(void)
{
  struct file *f;
  int n;
  uint64 p;

  argaddr(1, &p);
  argint(2, &n);
  if (argfd(0, 0, &f) < 0)
    return -1;

  return filewrite(f, p, n);
}

uint64
sys_close(void)
{
  int fd;
  struct file *f;

  if (argfd(0, &fd, &f) < 0)
    return -1;
  myproc()->ofile[fd] = 0;
  fileclose(f);
  return 0;
}

uint64
sys_fstat(void)
{
  struct file *f;
  uint64 st; // user pointer to struct stat

  argaddr(1, &st);
  if (argfd(0, 0, &f) < 0)
    return -1;
  return filestat(f, st);
}

// Create the path new as a link to the same inode as old.
static uint64
do_link(void)
{
  char name[DIRSIZ], new[MAXPATH], old[MAXPATH];
  struct inode *dp, *ip;

  if (argstr(0, old, MAXPATH) < 0 || argstr(1, new, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((ip = namei(old)) == 0) {
    end_op();
    return -1;
  }

  ilock(ip);
  if (ip->type == T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  if (ip->nlink >= NLINK_MAX) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  ip->nlink++;
  iupdate(ip);
  iunlock(ip);

  if ((dp = nameiparent(new, name)) == 0)
    goto bad;
  ilock(dp);
  if (dp->nlink == 0) {
    iunlockput(dp);
    goto bad;
  }
  if (dp->dev != ip->dev || dirlink(dp, name, ip->inum) < 0) {
    iunlockput(dp);
    goto bad;
  }
  iunlockput(dp);
  iput(ip);
  end_op();
  return 0;

bad:
  ilock(ip);
  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);
  end_op();
  return -1;
}

// Is the directory dp empty except for "." and ".."?
static int
isdirempty(struct inode *dp)
{
  int off;
  struct dirent de;

  for (off = 2 * sizeof(de); off < dp->size; off += sizeof(de)) {
    if (readi(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
      panic("isdirempty: readi");
    if (de.inum != 0)
      return 0;
  }
  return 1;
}

static uint64
do_unlink(void)
{
  struct inode *ip, *dp;
  struct dirent de;
  char name[DIRSIZ], path[MAXPATH];
  uint off;

  if (argstr(0, path, MAXPATH) < 0)
    return -1;

  begin_op();
  if ((dp = nameiparent(path, name)) == 0) {
    end_op();
    return -1;
  }

  ilock(dp);

  // Cannot unlink "." or "..".
  if (namecmp(name, ".") == 0 || namecmp(name, "..") == 0)
    goto bad;

  if ((ip = dirlookup(dp, name, &off)) == 0)
    goto bad;
  ilock(ip);

  if (ip->nlink < 1)
    panic("unlink: nlink < 1");
  if (ip->type == T_DIR && !isdirempty(ip)) {
    iunlockput(ip);
    goto bad;
  }

  memset(&de, 0, sizeof(de));
  if (writei(dp, 0, (uint64)&de, off, sizeof(de)) != sizeof(de))
    panic("unlink: writei");
  if (ip->type == T_DIR) {
    dp->nlink--;
    iupdate(dp);
  }
  iunlockput(dp);

  ip->nlink--;
  iupdate(ip);
  iunlockput(ip);
  end_op();
  return 0;

bad:
  iunlockput(dp);
  end_op();
  return -1;
}

static struct inode *
create(char *path, short type, short major, short minor)
{
  struct inode *ip, *dp;
  char name[DIRSIZ];

  if ((dp = nameiparent(path, name)) == 0)
    return 0;

  ilock(dp);

  if (dp->nlink == 0) {
    iunlockput(dp);
    return 0;
  }

  // A new directory's ".." adds a link to its parent.
  if (type == T_DIR && dp->nlink >= NLINK_MAX) {
    iunlockput(dp);
    return 0;
  }

  if ((ip = dirlookup(dp, name, 0)) != 0) {
    iunlockput(dp);
    ilock(ip);
    if (type == T_FILE && (ip->type == T_FILE || ip->type == T_DEVICE))
      return ip;
    iunlockput(ip);
    return 0;
  }

  if ((ip = ialloc(dp->dev, type)) == 0) {
    iunlockput(dp);
    return 0;
  }

  ilock(ip);
  ip->major = major;
  ip->minor = minor;
  ip->nlink = 1;
  iupdate(ip);

  if (type == T_DIR) {
    // xv6 does not count "." in the directory's link count.
    if (dirlink(ip, ".", ip->inum) < 0 || dirlink(ip, "..", dp->inum) < 0)
      goto fail;
  }

  if (dirlink(dp, name, ip->inum) < 0)
    goto fail;

  if (type == T_DIR) {
    dp->nlink++;
    iupdate(dp);
  }

  iunlockput(dp);
  return ip;

fail:
  ip->nlink = 0;
  iupdate(ip);
  iunlockput(ip);
  iunlockput(dp);
  return 0;
}

static uint64
do_open(void)
{
  char path[MAXPATH];
  int fd, omode;
  struct file *f;
  struct inode *ip;
  int n;

  argint(1, &omode);
  if ((n = argstr(0, path, MAXPATH)) < 0)
    return -1;

  begin_op();

  if (omode & O_CREATE) {
    ip = create(path, T_FILE, 0, 0);
    if (ip == 0) {
      end_op();
      return -1;
    }
  } else {
    if ((ip = namei(path)) == 0) {
      end_op();
      return -1;
    }
    ilock(ip);
    if (ip->type == T_DIR && omode != O_RDONLY) {
      iunlockput(ip);
      end_op();
      return -1;
    }
  }

  if (ip->type == T_DEVICE && (ip->major < 0 || ip->major >= NDEV)) {
    iunlockput(ip);
    end_op();
    return -1;
  }

  if ((f = filealloc()) == 0 || (fd = fdalloc(f)) < 0) {
    if (f)
      fileclose(f);
    iunlockput(ip);
    end_op();
    return -1;
  }

  if (ip->type == T_DEVICE) {
    f->type = FD_DEVICE;
    f->major = ip->major;
  } else {
    f->type = FD_INODE;
    f->off = 0;
  }

  f->ip = ip;
  f->append = (omode & O_APPEND) != 0;
  f->readable = !(omode & O_WRONLY);
  f->writable = (omode & O_WRONLY) || (omode & O_RDWR);

  if ((omode & O_TRUNC) && ip->type == T_FILE)
    itrunc(ip);

  iunlock(ip);
  end_op();
  return fd;
}

static uint64
do_mkdir(void)
{
  char path[MAXPATH];
  struct inode *ip;

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = create(path, T_DIR, 0, 0)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

static uint64
do_mknod(void)
{
  struct inode *ip;
  char path[MAXPATH];
  int major, minor;

  begin_op();
  argint(1, &major);
  argint(2, &minor);
  if (argstr(0, path, MAXPATH) < 0 ||
      (ip = create(path, T_DEVICE, major, minor)) == 0) {
    end_op();
    return -1;
  }
  iunlockput(ip);
  end_op();
  return 0;
}

uint64
sys_chdir(void)
{
  char path[MAXPATH];
  struct inode *ip;
  struct proc *p = myproc();

  begin_op();
  if (argstr(0, path, MAXPATH) < 0 || (ip = namei(path)) == 0) {
    end_op();
    return -1;
  }
  ilock(ip);
  if (ip->type != T_DIR) {
    iunlockput(ip);
    end_op();
    return -1;
  }
  iunlock(ip);
  iput(p->cwd);
  end_op();
  p->cwd = ip;
  return 0;
}

uint64
sys_exec(void)
{
  char path[MAXPATH], *argv[MAXARG];
  int i;
  uint64 uargv, uarg;

  argaddr(1, &uargv);
  if (argstr(0, path, MAXPATH) < 0)
    return -1;

  memset(argv, 0, sizeof(argv));
  for (i = 0;; i++) {
    if (i >= NELEM(argv))
      goto bad;
    if (fetchaddr(uargv + sizeof(uint64) * i, (uint64 *)&uarg) < 0)
      goto bad;
    if (uarg == 0) {
      argv[i] = 0;
      break;
    }
    argv[i] = kalloc();
    if (argv[i] == 0)
      goto bad;
    if (fetchstr(uarg, argv[i], PGSIZE) < 0)
      goto bad;
  }

  int ret = kexec(path, argv);

  for (i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);

  return ret;

bad:
  for (i = 0; i < NELEM(argv) && argv[i] != 0; i++)
    kfree(argv[i]);
  return -1;
}

uint64
sys_pipe(void)
{
  uint64 fdarray;
  struct file *rf, *wf;
  int fd0, fd1;
  struct proc *p = myproc();

  argaddr(0, &fdarray);
  if (pipealloc(&rf, &wf) < 0)
    return -1;

  fd0 = -1;
  if ((fd0 = fdalloc(rf)) < 0 || (fd1 = fdalloc(wf)) < 0) {
    if (fd0 >= 0)
      p->ofile[fd0] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }

  if (copyout(p->pagetable, p->sz, fdarray, (char *)&fd0, sizeof(fd0)) < 0 ||
      copyout(p->pagetable, p->sz, fdarray + sizeof(fd0), (char *)&fd1,
              sizeof(fd1)) < 0) {
    p->ofile[fd0] = 0;
    p->ofile[fd1] = 0;
    fileclose(rf);
    fileclose(wf);
    return -1;
  }
  return 0;
}

// Take the namespace lock before the helper starts a log transaction.
uint64
sys_link(void)
{
  acquiresleep(&namespace_lock);
  uint64 result = do_link();
  releasesleep(&namespace_lock);
  return result;
}

uint64
sys_unlink(void)
{
  acquiresleep(&namespace_lock);
  uint64 result = do_unlink();
  releasesleep(&namespace_lock);
  return result;
}

uint64
sys_open(void)
{
  int mode;
  argint(1, &mode);

  acquiresleep(&namespace_lock);

  if (mode & O_TRUNC)
    acquiresleep(&writegate);

  uint64 result = do_open();

  if (mode & O_TRUNC)
    releasesleep(&writegate);

  releasesleep(&namespace_lock);
  return result;
}

uint64
sys_mkdir(void)
{
  acquiresleep(&namespace_lock);
  uint64 result = do_mkdir();
  releasesleep(&namespace_lock);
  return result;
}

uint64
sys_mknod(void)
{
  acquiresleep(&namespace_lock);
  uint64 result = do_mknod();
  releasesleep(&namespace_lock);
  return result;
}

// Walk from dir toward root. The namespace lock keeps ".." stable.
static int
below(struct inode *dir, struct inode *ancestor)
{
  struct inode *cur = idup(dir);

  while (cur != ancestor && cur->inum != ROOTINO) {
    ilock(cur);
    struct inode *up = 0;
    if (cur->type == T_DIR && cur->nlink)
      up = dirlookup(cur, "..", 0);
    iunlockput(cur);

    if (!up)
      return -1;
    cur = up;
  }

  int found = cur == ancestor;
  iput(cur);
  return found;
}

// Rewrite an existing directory entry at a known offset.
static void
setentry(struct inode *dp, uint off, char *name, uint inum)
{
  struct dirent entry = {0};

  strncpy(entry.name, name, DIRSIZ);
  entry.inum = inum;
  if (writei(dp, 0, (uint64)&entry, off, sizeof(entry)) != sizeof(entry))
    panic("rename existing entry");
}

static int
renamepaths(char *oldpath, char *newpath)
{
  char old[DIRSIZ], new[DIRSIZ];
  struct inode *src = 0, *dst = 0;
  struct inode *from = nameiparent(oldpath, old);
  struct inode *to = nameiparent(newpath, new);
  uint so, destoff, parentoff = 0;
  int result = -1;

  if (!from || !to || namecmp(old, ".") == 0 || namecmp(old, "..") == 0 ||
      namecmp(new, ".") == 0 || namecmp(new, "..") == 0)
    goto done;

  ilock(from);
  if (from->type == T_DIR && from->nlink)
    src = dirlookup(from, old, &so);
  iunlock(from);
  if (!src)
    goto done;

  ilock(to);
  int valid = to->type == T_DIR && to->nlink;
  if (valid)
    dst = dirlookup(to, new, &destoff);
  iunlock(to);
  if (!valid)
    goto done;

  // This also covers two hard links that already name the same file.
  if (src == dst) {
    result = 0;
    goto done;
  }

  ilock(src);
  int dir = src->type == T_DIR;
  iunlock(src);

  if (dir && below(to, src) != 0)
    goto done;

  if (dst) {
    ilock(dst);
    valid = dir == (dst->type == T_DIR) && (!dir || isdirempty(dst));
    iunlock(dst);
    if (!valid || dst == from || dst == to)
      goto done;
  }

  ilock(from);
  if (to != from)
    ilock(to);
  ilock(src);
  if (dst)
    ilock(dst);

  if (dir && from != to) {
    if (!dst && to->nlink == NLINK_MAX)
      goto unlock;

    struct inode *up = dirlookup(src, "..", &parentoff);
    if (up)
      iput(up);
    if (up != from)
      goto unlock;
  }

  if (dst) {
    setentry(to, destoff, new, src->inum);
  } else if (from == to) {
    // A fresh name in the same directory fits in the original entry.
    setentry(from, so, new, src->inum);
    result = 0;
    goto unlock;
  } else if (dirlink(to, new, src->inum) < 0) {
    goto unlock;
  }

  // The destination now exists, so the old entry can be cleared.
  setentry(from, so, "", 0);

  if (dir && from != to) {
    setentry(src, parentoff, "..", to->inum);
    from->nlink--;
    if (!dst)
      to->nlink++;
    iupdate(from);
  }

  if (dst) {
    if (dir && from == to)
      to->nlink--;
    dst->nlink--;
    iupdate(dst);
  }

  if (dir)
    iupdate(to);
  result = 0;

unlock:
  if (dst)
    iunlock(dst);
  iunlock(src);
  if (from != to)
    iunlock(to);
  iunlock(from);

done:
  if (dst)
    iput(dst);
  if (src)
    iput(src);
  if (to)
    iput(to);
  if (from)
    iput(from);
  return result;
}

uint64
sys_rename(void)
{
  char old[MAXPATH], new[MAXPATH];

  if (argstr(0, old, sizeof(old)) < 0 || argstr(1, new, sizeof(new)) < 0)
    return -1;

  acquiresleep(&namespace_lock);
  begin_op();
  int r = renamepaths(old, new);
  end_op();
  releasesleep(&namespace_lock);
  return r;
}