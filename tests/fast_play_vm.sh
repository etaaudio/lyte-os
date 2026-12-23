set -euo pipefail
cd ~/lyte/build/eta-sender/linux; c=../eta-protocol/common;   # both put there by ./build.sh play
 mkdir -p ~/out
gcc -O2 -std=c11 -D_GNU_SOURCE -I$c eta-send/{main,net_tx,net_tx_udp,status,player}.c ../tests/stub_drv.c $c/eta_{conf,proto,timeline,clock,testsignal,format,decode,flac}.c -o ~/out/eta-send-fast -lm -lpthread
cd ~/lyte
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -DRX_IF='"eth8"' -DRX_CMDLINE='"/tmp/lyte-fast.txt"' -Ieta-protocol/common rx/{main,net,eta}.c eta-protocol/common/eta_{proto,timeline,testsignal}.c tests/play_dac.c -o ~/out/play_fast
sudo bash tests/play_fast.sh ~/out/play_fast ~/out/eta-send-fast
