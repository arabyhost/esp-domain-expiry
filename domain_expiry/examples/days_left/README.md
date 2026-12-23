# Days left

Prints how many days are left for a few domain names, and asks again twice a day. A name with
less than 30 days left is printed as a warning.

1. Write your domain names in `domains` in [main/days_left.c](main/days_left.c).
2. Set the network in `idf.py menuconfig`, under **Example Connection Configuration**.
3. Run `idf.py flash monitor`.

```
I (3521) days_left: example.com: 2027-08-13, 232 days left
I (4730) days_left: wikipedia.org: 2028-01-13, 386 days left
```

Two settings in [sdkconfig.defaults](sdkconfig.defaults) matter in your own project too: the
task that asks needs 8 KB of stack for TLS, and an application with TLS and Wi-Fi does not fit
the smallest partition.
