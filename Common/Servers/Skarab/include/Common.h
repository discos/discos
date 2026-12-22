#ifndef _COMMON_H_
#define _COMMON_H_

/* ************************************************************************************************************ */
/* OAC Osservatorio Astronomico di Cagliari                                                                     */
/* $Id: SRTMistralImpl.h,v 1.1 2023-01-09 14:15:07 c.migoni Exp $						                        */
/*                                                                                                              */
/* This code is under GNU General Public Licence (GPL).                                                         */
/*                                                                                                              */
/* Who                                when            What                                                      */
/* Carlo Migoni(carlo.migoni@inaf.it) 16/03/2023      Creation                                                  */
/* Carlo Migoni(carlo.migoni@inaf.it)                                                                           */


// Only the external backend header advertises the spectral sample size.
#define SAMPLESIZE sizeof(float)

#define SENDBUFFERSIZE 512
#define RECBUFFERSIZE 512
#define MAX_SECTION_NUMBER 14
#define MAX_BOARDS_NUMBER 14

#define DEFAULT_INTEGRATION 40  // milliseconds of integration
#define MIN_INTEGRATION 5  // milliseconds of integration
#define MAX_INTEGRATION 1000  // milliseconds of integration

// TotalPower limits at SRT. Medicina uses the DIMED board 8 limits.
#define MAX_ATTENUATION 15.0
#define MIN_ATTENUATION 0.0

#define FLOW_NUMBER 1
#endif /*COMMON_H_*/
