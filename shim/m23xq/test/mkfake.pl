# Fake payload in mkpayload.py's format: code segment + 20 MiB pseudo-random data segment with bss, plus an ADT blob.
use strict; my($code,$out)=@ARGV; open F,'<:raw',$code; local $/; my $c=<F>;
my $vb=0xfffffe0006000000; my $pb=0x10c000000; my $ms=0x73f00000; srand 1; my $d=pack 'V*',map{int rand 2**32}1..(5*1024*1024); my $adt=pack('V2',3,1).('ADT!'x500);
my @s=([$vb+0x4000,0x4000,$c],[$vb+0x100000,0x1800000,$d]); my $ke=$vb+0x1900000; my $o="\0"x(0x2a8+64); my @t;
for(@s){push @t,[$$_[0],$$_[1],length $o,length $$_[2]]; $o.=$$_[2]; $o.="\0"x(-length($o)&15)} my $ao=length $o; $o.=$adt; $o.="\0"x(-length($o)&15);
substr($o,0,16)=pack 'a8VV','SWEETXNU',1,2; substr($o,16,56)=pack 'Q<7',$vb,$vb+0x4000,$ao,length $adt,$ke,$pb,$ms; my $cl='cpus=1 test'; substr($o,0x48,length $cl)=$cl;
substr($o,0x2a8+32*$_,32)=pack 'Q<4',@{$t[$_]} for 0,1; open F,'>:raw',$out; print F $o; print length $o,"\n";
