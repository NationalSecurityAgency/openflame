#!/bin/sh

# "$@"
# STATUS=$?

# if [[ $STATUS -gt 128 ]] ; then
#        echo "Process exited with signal $(( $STATUS - 128 ))"
# fi
# exit $STATUS

print_usage()
{
    # $1 = stream number (1=stdout, 2=stderr)
    echo "Usage: $0 [-h] [-x STATUS] [-s SIGNUM] COMMAND [ARGS..]" >&$1
    echo "" >&$1
    echo "Returns 0 if COMMAND returns STATUS (default 0) or killed by SIGNUM; otherwise 1." >&$1
}

OPTS=$(getopt -o +hx:s: -n $0 -- "$@")
if [ $? != 0 ]; then
    print_usage 2
    exit 1
fi

STATUS=0
SIGNUM=0
while true; do
    case "$1" in
        -x ) STATUS="$2" ; shift ; shift ;;
        -s ) SIGNUM="$2" ; shift ; shift ;;
        -h ) print_usage 1 ; exit 0 ;;
        -- ) shift ; break ;;
        *  ) break ;;
    esac
done

if [ $SIGNUM -gt 0 ] ; then
    EXPECT="signal $SIGNUM"
    STATUS="$(( $SIGNUM + 128 ))"
else
    EXPECT="status $STATUS"
fi

command "$@"
RC=$?

if [ $RC -le 128 ] ; then
    GOT="got status $RC"
else
    GOT="got signal $(( $RC - 128 ))"
fi

if [ $RC -eq $STATUS ] ; then
    exit 0
else
    echo "Expected $EXPECT, $GOT" >&2
    exit 1
fi
