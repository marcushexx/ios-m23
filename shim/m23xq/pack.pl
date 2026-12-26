#!/usr/bin/perl
# Wrap Image in a boot.img v2 that keeps this phone's own header, ramdisk and DTB.
# usage: pack.pl stock-boot.img Image out.img [ramdisk]   (ramdisk = SWEETXNU payload)
use strict; use warnings; use Digest::SHA;
my ($stock, $image, $out, $rdfile) = @ARGV;
sub slurp { open my $f, '<:raw', $_[0] or die "$_[0]: $!"; local $/; <$f> }
my $b = slurp($stock); my $k = slurp($image);
die "bad magic" unless substr($b, 0, 8) eq 'ANDROID!';
my ($ks, $ka, $rs, $ra, $ss, $sa, $ta, $pg, $hv) = unpack 'V9', substr($b, 8, 36);
my $dtbo = unpack 'V', substr($b, 1632, 4); my $ds = unpack 'V', substr($b, 1648, 4);
die "unexpected header" unless $hv == 2 && $pg == 4096 && !$ss && !$dtbo;
die "not an arm64 Image" unless substr($k, 56, 4) eq "ARM\x64";
die "Image not padded to image_size" unless length($k) == unpack 'Q<', substr($k, 16, 8);
my $r = sub { int(($_[0] + $pg - 1) / $pg) * $pg };
my $ro = $pg + $r->($ks); my $do = $ro + $r->($rs);
my $ramdisk = substr($b, $ro, $rs); $ramdisk = slurp($rdfile) if defined $rdfile; my $dtb = substr($b, $do, $ds);
die "no dtb" unless substr($dtb, 0, 4) eq "\xd0\x0d\xfe\xed";
my $h = substr($b, 0, $pg);
substr($h, 8, 4) = pack 'V', length $k;
substr($h, 16, 4) = pack "V", length $ramdisk;
my $sha = Digest::SHA->new(1);
$sha->add($_, pack 'V', length $_) for $k, $ramdisk, '', '', $dtb;
substr($h, 576, 32) = $sha->digest . "\0" x 12;
my $pad = sub { $_[0] . "\0" x ($r->(length $_[0]) - length $_[0]) };
my $o = $h . $pad->($k) . $pad->($ramdisk) . $pad->($dtb) . 'SEANDROIDENFORCE';
die "image does not fit the boot partition" if length($o) > length($b);
$o .= "\0" x (length($b) - length($o));	# exactly the size of the partition
open my $f, '>:raw', $out or die $!; print $f $o; close $f;
printf "%s: %d bytes, kernel %d, ramdisk %d, dtb %d\n", $out, length $o, length $k, length $ramdisk, $ds;
