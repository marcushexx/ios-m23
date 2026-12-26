# Fail if the raw Image's code contains FP/SIMD instructions (op0 bits 28:25 = x111, or SIMD load/store x1x0 with V=1).
use strict; my ($f,$end)=@ARGV; open F,'<:raw',$f; local $/; my $d=<F>; my $n=0;
for(my $i=0x40;$i<hex $end;$i+=4){ my $w=unpack 'V',substr($d,$i,4); next unless $w; my $o=($w>>25)&15;
 if(($o&7)==7 || (($o&5)==4 && ($w>>26)&1)){ $n++; printf "  simd at 0x%x: %08x\n",$i,$w if $n<=6 } }
print "SIMD instructions: $n\n"; exit($n?1:0);
