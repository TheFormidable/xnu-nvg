#!/bin/bash
perl -e 'alarm 60; exec @ARGV' $HOME/xnu-nvg-work/medicion/bin/nvg-gpu -l 1 2>/dev/null
