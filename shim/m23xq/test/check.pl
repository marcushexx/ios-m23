# Compare memory dumps from QEMU with the payload.
use strict; my($pl,$rep,$mem)=map{open my $f,'<:raw',$_ or die "$_ $!"; local $/; <$f>}@ARGV; my $bad=0; sub t{printf "  %-44s %s\n",$_[0],$_[1]?'OK':'FAIL'; $bad++ unless $_[1]}
my($mk,$ba,$el,$sc,$pc)=unpack 'Q<5',$rep; my $pb=0x10c000000; my $adt=0x10c000000+0x1900000;
t('kernel reached',$mk==0x4b4f584e55464b21); t('EL1, MMU off',$el==4 && !($sc&1)); t('entry address',$pc==$pb+0x4000);
my $b=substr $rep,0x100,736; my($rv,$vb,$phys,$ms,$top)=unpack 'V x4 Q<4',$b; my @v=unpack 'Q<6',substr $b,40,48; my $dt=unpack 'Q<',substr $b,96,8; my $dl=unpack 'V',substr $b,104,4;
t('boot_args address',$ba==(($adt+2008+0x3fff)&~0x3fff)); t('revision/version',$rv==0x20002); t('virt/phys base, size',$vb==0xfffffe0006000000 && $phys==$pb && $ms==0x73f00000); t('topOfKernelData',$top==$ba+0x4000);
t('screen a0000000 1080x2408 stride 4320',"@v"eq"@{[0xa0000000,1,4320,1080,2408,32]}"); t('ADT pointer and size',$dt==0xfffffe0006000000+0x1900000 && $dl==2008); t('command line',unpack('Z608',substr $b,108) eq 'cpus=1 test');
my $o=0; for my $i(0,1){my($va,$vs,$fo,$fs)=unpack 'Q<4',substr $pl,0x2a8+32*$i,32; my $a=$va-0xfffffe0006000000; t("segment $i data ($fs bytes)",substr($mem,$a,$fs) eq substr($pl,$fo,$fs)); t("segment $i bss zeroed",substr($mem,$a+$fs,$vs-$fs) !~ /[^\0]/)}
my $ao=unpack 'Q<',substr $pl,32,8; t('ADT copied',substr($mem,0x1900000,2008) eq substr($pl,$ao,2008)); exit $bad?1:0;
