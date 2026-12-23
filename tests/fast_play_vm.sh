set -euo pipefail
cd ~/lyte/eta-src/linux; c=../common; mkdir -p ~/out
gcc -O2 -std=c11 -D_GNU_SOURCE -I$c eta-send/{main,net_tx,net_tx_udp,status,player}.c ../tests/stub_drv.c $c/eta_{conf,proto,timeline,clock,testsignal,format,decode,flac}.c -o ~/out/eta-send-fast -lm -lpthread
cd ~/lyte
gcc -std=gnu11 -g -O2 -Wall -Wextra -Werror -DRX_IF='"eth8"' -DRX_CMDLINE='"/tmp/lyte-fast.txt"' -Ieta-src/common rx/{main,net,eta}.c eta/*.c tests/play_dac.c eta-src/common/eta_testsignal.c -o ~/out/play_fast
sudo bash tests/play_fast.sh ~/out/play_fast ~/out/eta-send-fast
