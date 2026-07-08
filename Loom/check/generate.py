#!/usr/bin/env python3

import os
import sys

# options
timeout = 60

# generate.py check-pi
(path, target) = os.path.split( sys.argv[1] )
exe            = target[6:]

# Run valgrind test?
if len(sys.argv) == 3 and sys.argv[2] == 'valgrind':
    use_valgrind = True
else:
    use_valgrind = False

s = open( target, 'w')

s.write("""#!/usr/bin/env python3

import os
import sys
import re
import subprocess
import select
import datetime

sys.stdout.write( 'CHECK> running timed test %s\\n')
start = datetime.datetime.now()
P     = subprocess.Popen( './%s > /dev/null ', shell=True, stderr=subprocess.PIPE)
while(P.poll() is None):
 select.select([], [], [], 0.1)
 now = datetime.datetime.now()
 if (now - start).seconds > %d:
  P.kill()
  P.wait()
if not os.WIFEXITED(P.returncode) or os.WEXITSTATUS(P.returncode) != 0:
 sys.stdout.write( P.stderr.read().decode() )
 sys.stdout.write( 'ERROR> non-zero return value %%d\\n' %% P.returncode)
 sys.exit(1)

""" % ( exe, exe, timeout) )

if use_valgrind:
    s.write("""
sys.stdout.write( 'CHECK> running valgrind test %s\\n')

e = re.compile( r'ERROR SUMMARY: ([0-9]+) errors')
l = re.compile( r'lost: ([0-9,]+)')

P = subprocess.Popen( 'valgrind --leak-check=full ./%s 2>&1 | grep -E "ERROR| lost:"', shell=True, stdout=subprocess.PIPE)

error = 0
lost  = 0

for line in P.stdout:
 m = e.search(line.decode())
 if m:
  error = int(m.group(1))
 else:
  m = l.search(line.decode())
  if m:
   v = m.group(1).replace( ',', '')
   lost += int(v)

P.wait()

if error > 0 or lost > 0:
 sys.stdout.write( 'ERROR> error = %%u  lost = %%u\\n' %% (error, lost))
 sys.exit(1)
else:
 sys.exit(0)
""" % (exe, exe))

s.close()

os.chmod( target, 0o750)
