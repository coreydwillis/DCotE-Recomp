libhydrogen (https://github.com/jedisct1/libhydrogen) at commit 05d569efd91bde52f722f29b5937df99c75d22bc, the same
version psycoopdx builds. ISC license, see LICENSE. mp_net.h includes hydrogen.c for PsyNet's encrypted relay (#244):
the key exchange (hydro_kx N) and secretbox. Unchanged; DCotE-Recomp keeps the same copy in CoC-Recomp/hydrogen.
